#include "engine/SymbolNavigator.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace avsprism::engine {

namespace {

std::string toLowerAscii(std::string_view s) {
    std::string out(s.size(), '\0');
    std::transform(s.begin(), s.end(), out.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return out;
}

std::string pathToUtf8(const std::filesystem::path& p) {
    const auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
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

std::string formatCompactNumber(double v) {
    char buf[48]{};
    if (std::abs(v - std::round(v)) < 1e-6 && std::abs(v) < 1e12) {
        std::snprintf(buf, sizeof(buf), "%.0f", std::round(v));
    } else {
        std::snprintf(buf, sizeof(buf), "%.4g", v);
    }
    return buf;
}

HoverInfo buildFunctionHover(const avs::FunctionSignature& sig, SymbolKind kind,
                             const FunctionDocs* docs, std::size_t tok_start,
                             std::size_t tok_end) {
    HoverInfo info;
    info.kind = kind;
    info.title = sig.name;
    info.signature = sig;
    info.signature_text = sig.formatSignature();
    info.token_start = tok_start;
    info.token_end = tok_end;

    const FunctionDoc* fn_doc = (docs != nullptr) ? docs->find(sig.name) : nullptr;
    const bool is_script_def = (kind == SymbolKind::LocalFunction ||
                                kind == SymbolKind::ImportedFunction ||
                                kind == SymbolKind::AutoloadAvsiFunction);

    if (is_script_def && !sig.doc_comment.empty()) {
        info.summary = sig.doc_comment;
    } else if (fn_doc != nullptr && !fn_doc->summary.empty()) {
        info.summary = fn_doc->summary;
    } else if (!sig.doc_comment.empty()) {
        info.summary = sig.doc_comment;
    }

    for (const auto& p : sig.params) {
        HoverParamInfo hp;
        hp.name = p.name;
        hp.type_display = std::string(avs::paramTypeName(p.type));
        hp.default_value = p.default_value;
        if (docs != nullptr && !p.name.empty()) {
            if (const auto* pd = docs->findParam(sig.name, p.name)) {
                if (hp.default_value.empty()) {
                    hp.default_value = pd->default_value;
                }
                if (pd->min_value.has_value() && pd->max_value.has_value()) {
                    hp.range_text = formatCompactNumber(*pd->min_value) + " .. " +
                                    formatCompactNumber(*pd->max_value);
                }
                hp.description = pd->description;
            }
        }
        info.params.push_back(std::move(hp));
    }

    switch (kind) {
        case SymbolKind::LocalFunction:
            info.badge = "Local Function";
            info.navigable = sig.definition_line > 0;
            info.location_text = "Defined on line " + std::to_string(sig.definition_line) +
                                 "  \xE2\x80\xA2  F12 / Ctrl+Click";
            break;
        case SymbolKind::ImportedFunction:
            info.badge = "Imported .avsi";
            info.navigable = !sig.origin_path.empty() && sig.definition_line > 0;
            info.location_text = "Defined in " + sig.origin_file + ":" +
                                 std::to_string(sig.definition_line) +
                                 "  \xE2\x80\xA2  F12 / Ctrl+Click";
            break;
        case SymbolKind::AutoloadAvsiFunction:
            info.badge = "Autoload .avsi";
            info.navigable = !sig.origin_path.empty() && sig.definition_line > 0;
            info.location_text = "Defined in " +
                                 (sig.origin_file.empty() ? std::string("autoload")
                                                          : sig.origin_file) +
                                 ":" + std::to_string(sig.definition_line) +
                                 "  \xE2\x80\xA2  F12 / Ctrl+Click";
            break;
        case SymbolKind::PluginFilter:
            info.badge = "Plugin";
            info.navigable = false;
            info.location_text = sig.origin_file.empty()
                                     ? "External AviSynth+ plugin"
                                     : ("Plugin: " + sig.origin_file);
            break;
        case SymbolKind::InternalFilter:
        default:
            info.badge = "Internal";
            info.navigable = false;
            info.location_text = "Built-in AviSynth+ filter";
            break;
    }
    return info;
}

}  // namespace

std::optional<HoverInfo> SymbolNavigator::resolveHover(const NavigationContext& ctx,
                                                       std::size_t byte_offset) {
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

    // 1. Hover over Import("...") path string
    if (const auto imp = detectImportStringAt(ctx.script_utf8, clamped, cursor)) {
        HoverInfo info;
        info.kind = SymbolKind::ImportFile;
        info.badge = "Import";
        info.title = imp->raw_path;
        info.signature_text = "Import(\"" + imp->raw_path + "\")";
        info.token_start = imp->start;
        info.token_end = imp->end;

        auto resolved =
            resolveImportPath(imp->raw_path, base_dir, ctx.autoload_dirs, ctx.open_buffer_reader);
        if (!resolved.has_value()) {
            info.summary = "Script file not found relative to current script or autoload folders.";
            info.location_text = "Unresolved path";
            info.navigable = false;
            return info;
        }
        info.navigable = true;
        info.location_text = pathToUtf8(*resolved) + "  \xE2\x80\xA2  F12 / Ctrl+Click to open";
        if (auto content = readScriptBuffer(*resolved, ctx.open_buffer_reader)) {
            const auto parsed = ScriptAnalyzer::analyze(*content);
            if (!parsed.local_functions.empty()) {
                std::string list;
                const std::size_t show_n = std::min<std::size_t>(parsed.local_functions.size(), 5);
                for (std::size_t i = 0; i < show_n; ++i) {
                    if (i > 0) list += ", ";
                    list += parsed.local_functions[i].name;
                }
                if (parsed.local_functions.size() > show_n) {
                    list += ", ...";
                }
                info.summary = "Defines " + std::to_string(parsed.local_functions.size()) +
                               (parsed.local_functions.size() == 1 ? " function: " : " functions: ") +
                               list;
            } else {
                info.summary = "AviSynth script file";
            }
        }
        return info;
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

    // 2. Local function
    for (const auto& fn : analysis.local_functions) {
        if (toLowerAscii(fn.name) == lower_ident) {
            return buildFunctionHover(fn, SymbolKind::LocalFunction, ctx.docs,
                                      cursor.replace_start, cursor.replace_end);
        }
    }

    // 3. Imported function
    const auto imports = collectTransitiveImports(ctx, analysis);
    for (const auto& imp : imports) {
        for (const auto& fn : imp.analysis.local_functions) {
            if (toLowerAscii(fn.name) == lower_ident) {
                return buildFunctionHover(fn, SymbolKind::ImportedFunction, ctx.docs,
                                          cursor.replace_start, cursor.replace_end);
            }
        }
    }

    // 4. PluginCatalog (Autoload .avsi, Plugin, Internal)
    if (ctx.autocomplete != nullptr) {
        if (const auto sig = ctx.autocomplete->findSignature(ident)) {
            SymbolKind kind = SymbolKind::InternalFilter;
            if (sig->source == avs::FunctionSource::Plugin) {
                kind = SymbolKind::PluginFilter;
            } else if (sig->source == avs::FunctionSource::AutoloadScript) {
                kind = SymbolKind::AutoloadAvsiFunction;
            }
            return buildFunctionHover(*sig, kind, ctx.docs, cursor.replace_start,
                                      cursor.replace_end);
        }
    }
    if (const auto avsi_sig =
            findAutoloadFunction(lower_ident, ctx.autoload_dirs, ctx.open_buffer_reader)) {
        return buildFunctionHover(*avsi_sig, SymbolKind::AutoloadAvsiFunction, ctx.docs,
                                  cursor.replace_start, cursor.replace_end);
    }

    // 5. Fallback to FunctionDocs alone (if catalog hasn't loaded yet)
    if (ctx.docs != nullptr) {
        if (const auto* fdoc = ctx.docs->find(ident)) {
            avs::FunctionSignature synth;
            synth.name = fdoc->name;
            synth.source = avs::FunctionSource::Internal;
            for (const auto& pd : fdoc->params) {
                synth.params.push_back(avs::FunctionParam{
                    .name = pd.name,
                    .type = avs::ParamType::Any,
                    .is_named = true,
                    .default_value = pd.default_value,
                });
            }
            return buildFunctionHover(synth, SymbolKind::InternalFilter, ctx.docs,
                                      cursor.replace_start, cursor.replace_end);
        }
    }

    // 6. Local / global variable
    for (const auto& var : analysis.variables) {
        if (toLowerAscii(var.name) == lower_ident) {
            HoverInfo info;
            info.kind = SymbolKind::LocalVariable;
            info.title = var.name;
            info.badge = var.is_global ? "Global Var" : "Local Var";
            info.signature_text =
                (var.is_global ? std::string("global ") : std::string{}) + var.name + " : " +
                std::string(avs::paramTypeName(var.inferred_type));
            info.location_text = "Defined on line " + std::to_string(var.line) +
                                 "  \xE2\x80\xA2  F12 / Ctrl+Click";
            info.navigable = true;
            info.token_start = cursor.replace_start;
            info.token_end = cursor.replace_end;
            return info;
        }
    }

    // 7. Imported global variable
    for (const auto& imp : imports) {
        for (const auto& var : imp.analysis.variables) {
            if (var.is_global && toLowerAscii(var.name) == lower_ident) {
                HoverInfo info;
                info.kind = SymbolKind::ImportedGlobalVariable;
                info.title = var.name;
                info.badge = "Imported Global";
                info.signature_text = "global " + var.name + " : " +
                                      std::string(avs::paramTypeName(var.inferred_type));
                info.location_text = "Defined in " + pathToUtf8(imp.path.filename()) + ":" +
                                     std::to_string(var.line) +
                                     "  \xE2\x80\xA2  F12 / Ctrl+Click";
                info.navigable = true;
                info.token_start = cursor.replace_start;
                info.token_end = cursor.replace_end;
                return info;
            }
        }
    }

    return std::nullopt;
}

}  // namespace avsprism::engine
