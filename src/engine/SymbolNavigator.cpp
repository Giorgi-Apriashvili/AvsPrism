#include "engine/SymbolNavigator.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <fstream>
#include <queue>
#include <sstream>
#include <unordered_set>

namespace avsprism::engine {

namespace {

std::string toLowerAscii(std::string_view s) {
    std::string out(s.size(), '\0');
    std::transform(s.begin(), s.end(), out.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return out;
}

std::filesystem::path utf8ToPath(std::string_view s) {
    return std::filesystem::path(
        std::u8string(reinterpret_cast<const char8_t*>(s.data()), s.size()));
}

std::string pathToUtf8(const std::filesystem::path& p) {
    const auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

std::string canonicalKey(const std::filesystem::path& p) {
    if (p.empty()) {
        return {};
    }
    std::error_code ec;
    auto norm = std::filesystem::weakly_canonical(p, ec);
    if (ec) {
        norm = p.lexically_normal();
    }
    norm.make_preferred();
    return toLowerAscii(pathToUtf8(norm));
}

bool isIdentStart(char c) noexcept {
    const auto u = static_cast<unsigned char>(c);
    return std::isalpha(u) != 0 || c == '_';
}

bool isLanguageKeyword(std::string_view lower_ident) noexcept {
    static constexpr std::array<std::string_view, 12> kKw = {
        "function", "return", "global", "try",   "catch", "if",
        "else",     "while",  "for",    "true",  "false", "last",
    };
    return std::find(kKw.begin(), kKw.end(), lower_ident) != kKw.end();
}

}  // namespace

std::optional<std::string> SymbolNavigator::readScriptBuffer(
    const std::filesystem::path& path, const OpenBufferReader& open_buffer_reader) {
    if (open_buffer_reader) {
        if (auto open_buf = open_buffer_reader(path); open_buf.has_value()) {
            return open_buf;
        }
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return std::nullopt;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

std::optional<std::filesystem::path> SymbolNavigator::resolveImportPath(
    std::string_view raw_import_path, const std::filesystem::path& base_dir,
    const std::vector<std::filesystem::path>& autoload_dirs,
    const OpenBufferReader& open_buffer_reader) {
    if (raw_import_path.empty()) {
        return std::nullopt;
    }
    std::filesystem::path rel = utf8ToPath(raw_import_path);
    const auto try_candidate =
        [&](std::filesystem::path cand) -> std::optional<std::filesystem::path> {
        cand = cand.lexically_normal();
        cand.make_preferred();
        if (open_buffer_reader && open_buffer_reader(cand).has_value()) {
            return cand;
        }
        std::error_code ec;
        if (std::filesystem::is_regular_file(cand, ec) && !ec) {
            return cand;
        }
        return std::nullopt;
    };

    if (rel.is_absolute()) {
        return try_candidate(rel);
    }
    if (!base_dir.empty()) {
        if (auto hit = try_candidate(base_dir / rel)) {
            return hit;
        }
    }
    for (const auto& dir : autoload_dirs) {
        if (!dir.empty()) {
            if (auto hit = try_candidate(dir / rel)) {
                return hit;
            }
        }
    }
    return std::nullopt;
}

std::vector<SymbolNavigator::ImportedScript> SymbolNavigator::collectTransitiveImports(
    const NavigationContext& ctx, const ScriptAnalysis& root_analysis) {
    constexpr int kMaxDepth = 8;
    constexpr std::size_t kMaxFiles = 64;

    std::vector<ImportedScript> files;
    std::unordered_set<std::string> visited;
    if (!ctx.current_file_path.empty()) {
        visited.insert(canonicalKey(ctx.current_file_path));
    }

    struct QueueEntry {
        std::filesystem::path path;
        int depth = 0;
    };
    std::queue<QueueEntry> pending;

    const auto enqueue_list = [&](const std::vector<std::string>& raw_paths,
                                  const std::filesystem::path& base_dir, int depth) {
        if (depth > kMaxDepth) {
            return;
        }
        for (const auto& raw : raw_paths) {
            auto resolved = resolveImportPath(raw, base_dir, ctx.autoload_dirs,
                                              ctx.open_buffer_reader);
            if (!resolved.has_value()) {
                continue;
            }
            if (visited.insert(canonicalKey(*resolved)).second) {
                pending.push(QueueEntry{std::move(*resolved), depth});
            }
        }
    };

    const std::filesystem::path root_dir =
        ctx.current_file_path.empty() ? std::filesystem::path{} : ctx.current_file_path.parent_path();
    enqueue_list(root_analysis.import_paths, root_dir, 1);

    while (!pending.empty() && files.size() < kMaxFiles) {
        QueueEntry cur = std::move(pending.front());
        pending.pop();

        auto content = readScriptBuffer(cur.path, ctx.open_buffer_reader);
        if (!content.has_value()) {
            continue;
        }

        ScriptAnalysis parsed = ScriptAnalyzer::analyze(*content);
        const std::string fname = pathToUtf8(cur.path.filename());
        for (auto& fn : parsed.local_functions) {
            fn.source = avs::FunctionSource::AutoloadScript;
            fn.origin_file = fname;
            fn.origin_path = cur.path;
        }

        enqueue_list(parsed.import_paths, cur.path.parent_path(), cur.depth + 1);
        files.push_back(ImportedScript{std::move(cur.path), std::move(parsed)});
    }
    return files;
}

std::optional<avs::FunctionSignature> SymbolNavigator::findAutoloadFunction(
    std::string_view lower_name, const std::vector<std::filesystem::path>& autoload_dirs,
    const OpenBufferReader& open_buffer_reader) {
    for (const auto& dir : autoload_dirs) {
        std::error_code ec;
        if (dir.empty() || !std::filesystem::exists(dir, ec) ||
            !std::filesystem::is_directory(dir, ec)) {
            continue;
        }
        for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
            if (!entry.is_regular_file(ec)) {
                continue;
            }
            if (toLowerAscii(pathToUtf8(entry.path().extension())) != ".avsi") {
                continue;
            }
            auto content = readScriptBuffer(entry.path(), open_buffer_reader);
            if (!content.has_value()) {
                continue;
            }
            std::filesystem::path norm = entry.path();
            norm.make_preferred();
            const std::string fname = pathToUtf8(norm.filename());
            for (auto& sig : avs::parseAvsiFunctions(*content, fname, norm)) {
                if (toLowerAscii(sig.name) == lower_name) {
                    return sig;
                }
            }
        }
    }
    return std::nullopt;
}

std::optional<SymbolNavigator::ImportStringSpan> SymbolNavigator::detectImportStringAt(
    std::string_view script_utf8, std::size_t byte_offset, const CursorContext& cursor) {
    if (cursor.kind != CursorKind::StringPath ||
        toLowerAscii(cursor.string_callee) != "import") {
        return std::nullopt;
    }
    const std::size_t start = cursor.replace_start;
    if (start > script_utf8.size()) {
        return std::nullopt;
    }
    std::size_t end = start;
    while (end < script_utf8.size() && script_utf8[end] != '"' && script_utf8[end] != '\n' &&
           script_utf8[end] != '\r') {
        ++end;
    }
    if (end <= start || byte_offset < start || byte_offset > end) {
        return std::nullopt;
    }
    return ImportStringSpan{
        .raw_path = std::string(script_utf8.substr(start, end - start)),
        .start = start,
        .end = end,
    };
}

std::optional<DefinitionLocation> SymbolNavigator::resolveDefinition(
    const NavigationContext& ctx, std::size_t byte_offset) {
    if (ctx.script_utf8.empty()) {
        return std::nullopt;
    }
    const std::size_t clamped = std::min(byte_offset, ctx.script_utf8.size());
    const CursorContext cursor = ScriptAnalyzer::analyzeCursor(ctx.script_utf8, clamped);
    if (cursor.kind == CursorKind::Comment || cursor.kind == CursorKind::SliderTag) {
        return std::nullopt;
    }

    const std::filesystem::path base_dir =
        ctx.current_file_path.empty() ? std::filesystem::path{} : ctx.current_file_path.parent_path();

    // 1. Direct Import("...") path string
    if (const auto imp = detectImportStringAt(ctx.script_utf8, clamped, cursor)) {
        auto resolved =
            resolveImportPath(imp->raw_path, base_dir, ctx.autoload_dirs, ctx.open_buffer_reader);
        if (!resolved.has_value()) {
            return std::nullopt;
        }
        return DefinitionLocation{
            .kind = SymbolKind::ImportFile,
            .symbol_name = pathToUtf8(resolved->filename()),
            .file_path = std::move(*resolved),
            .line = 1,
            .column = 1,
            .is_current_file = (!ctx.current_file_path.empty() &&
                                canonicalKey(*resolved) == canonicalKey(ctx.current_file_path)),
            .token_start = imp->start,
            .token_end = imp->end,
        };
    }

    if (cursor.kind == CursorKind::StringPath || cursor.replace_end <= cursor.replace_start) {
        return std::nullopt;
    }
    const std::string_view ident =
        ctx.script_utf8.substr(cursor.replace_start, cursor.replace_end - cursor.replace_start);
    if (ident.empty() || !isIdentStart(ident.front())) {
        return std::nullopt;
    }
    const std::string lower_ident = toLowerAscii(ident);
    if (isLanguageKeyword(lower_ident)) {
        return std::nullopt;
    }

    const ScriptAnalysis analysis = ScriptAnalyzer::analyze(ctx.script_utf8);

    // 2. Local function in current script
    for (const auto& fn : analysis.local_functions) {
        if (toLowerAscii(fn.name) == lower_ident && fn.definition_line > 0) {
            return DefinitionLocation{
                .kind = SymbolKind::LocalFunction,
                .symbol_name = fn.name,
                .file_path = ctx.current_file_path,
                .line = fn.definition_line,
                .column = fn.definition_column,
                .is_current_file = true,
                .token_start = cursor.replace_start,
                .token_end = cursor.replace_end,
            };
        }
    }

    // 3. Transitive Import()ed functions
    const auto imports = collectTransitiveImports(ctx, analysis);
    for (const auto& imp : imports) {
        for (const auto& fn : imp.analysis.local_functions) {
            if (toLowerAscii(fn.name) == lower_ident && fn.definition_line > 0) {
                return DefinitionLocation{
                    .kind = SymbolKind::ImportedFunction,
                    .symbol_name = fn.name,
                    .file_path = imp.path,
                    .line = fn.definition_line,
                    .column = fn.definition_column,
                    .is_current_file = false,
                    .token_start = cursor.replace_start,
                    .token_end = cursor.replace_end,
                };
            }
        }
    }

    // 4. Autoloaded .avsi functions via PluginCatalog or autoload directory scan
    if (ctx.autocomplete != nullptr) {
        if (const auto sig = ctx.autocomplete->findSignature(ident);
            sig.has_value() && sig->source == avs::FunctionSource::AutoloadScript &&
            !sig->origin_path.empty() && sig->definition_line > 0) {
            return DefinitionLocation{
                .kind = SymbolKind::AutoloadAvsiFunction,
                .symbol_name = sig->name,
                .file_path = sig->origin_path,
                .line = sig->definition_line,
                .column = sig->definition_column,
                .is_current_file = (!ctx.current_file_path.empty() &&
                                    canonicalKey(sig->origin_path) ==
                                        canonicalKey(ctx.current_file_path)),
                .token_start = cursor.replace_start,
                .token_end = cursor.replace_end,
            };
        }
    }
    if (const auto avsi_sig =
            findAutoloadFunction(lower_ident, ctx.autoload_dirs, ctx.open_buffer_reader);
        avsi_sig.has_value() && avsi_sig->definition_line > 0) {
        return DefinitionLocation{
            .kind = SymbolKind::AutoloadAvsiFunction,
            .symbol_name = avsi_sig->name,
            .file_path = avsi_sig->origin_path,
            .line = avsi_sig->definition_line,
            .column = avsi_sig->definition_column,
            .is_current_file = false,
            .token_start = cursor.replace_start,
            .token_end = cursor.replace_end,
        };
    }

    // 5. Local / global variable in current script
    for (const auto& var : analysis.variables) {
        if (toLowerAscii(var.name) == lower_ident) {
            return DefinitionLocation{
                .kind = SymbolKind::LocalVariable,
                .symbol_name = var.name,
                .file_path = ctx.current_file_path,
                .line = var.line,
                .column = var.column,
                .is_current_file = true,
                .token_start = cursor.replace_start,
                .token_end = cursor.replace_end,
            };
        }
    }

    // 6. Imported global variable
    for (const auto& imp : imports) {
        for (const auto& var : imp.analysis.variables) {
            if (var.is_global && toLowerAscii(var.name) == lower_ident) {
                return DefinitionLocation{
                    .kind = SymbolKind::ImportedGlobalVariable,
                    .symbol_name = var.name,
                    .file_path = imp.path,
                    .line = var.line,
                    .column = var.column,
                    .is_current_file = false,
                    .token_start = cursor.replace_start,
                    .token_end = cursor.replace_end,
                };
            }
        }
    }

    return std::nullopt;
}

}  // namespace avsprism::engine
