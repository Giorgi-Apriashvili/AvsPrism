#include "engine/AutocompleteEngine.h"

#include <algorithm>
#include <array>
#include <cctype>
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

bool isBoundary(std::string_view s, std::size_t idx) noexcept {
    if (idx == 0) {
        return true;
    }
    const unsigned char prev = static_cast<unsigned char>(s[idx - 1]);
    const unsigned char cur = static_cast<unsigned char>(s[idx]);
    if (prev == '_' || prev == '.' || prev == '/' || prev == '\\') {
        return true;
    }
    return std::islower(prev) != 0 && std::isupper(cur) != 0;
}

constexpr std::array<const char*, 12> kKeywords = {
    "function", "return", "global", "try",   "catch", "if",
    "else",     "while",  "for",    "true",  "false", "last",
};

void completeFilePaths(const CursorContext& ctx, const std::filesystem::path& script_dir,
                       std::vector<CompletionItem>& out) {
    std::string raw = ctx.prefix;
    std::replace(raw.begin(), raw.end(), '\\', '/');

    std::string dir_part;
    std::string name_part = raw;
    if (const auto slash = raw.rfind('/'); slash != std::string::npos) {
        dir_part = raw.substr(0, slash + 1);
        name_part = raw.substr(slash + 1);
    }

    std::error_code ec;
    const std::filesystem::path base_dir =
        script_dir.empty() ? std::filesystem::current_path(ec) : script_dir;
    std::filesystem::path search_dir =
        dir_part.empty() ? base_dir
                         : std::filesystem::path(std::u8string(
                               reinterpret_cast<const char8_t*>(dir_part.data()), dir_part.size()));
    if (!search_dir.is_absolute() && !base_dir.empty()) {
        search_dir = base_dir / search_dir;
    }

    if (search_dir.empty() || !std::filesystem::exists(search_dir, ec) ||
        !std::filesystem::is_directory(search_dir, ec)) {
        return;
    }

    const std::string callee_low = toLowerAscii(ctx.string_callee);
    const bool want_dll = (callee_low == "loadplugin" || callee_low == "loadcplugin");
    const bool want_avs = (callee_low == "import");

    for (const auto& entry : std::filesystem::directory_iterator(search_dir, ec)) {
        const auto u8_name = entry.path().filename().u8string();
        std::string fname(reinterpret_cast<const char*>(u8_name.data()), u8_name.size());
        const bool is_dir = entry.is_directory(ec);
        if (!is_dir) {
            const auto u8_ext = entry.path().extension().u8string();
            const std::string ext = toLowerAscii(
                std::string_view(reinterpret_cast<const char*>(u8_ext.data()), u8_ext.size()));
            if (want_dll && ext != ".dll") {
                continue;
            }
            if (want_avs && ext != ".avsi" && ext != ".avs") {
                continue;
            }
        }

        std::vector<std::size_t> pos;
        const auto score = fuzzyScore(name_part, fname, &pos);
        if (!score.has_value()) {
            continue;
        }
        CompletionItem item;
        item.label = is_dir ? (fname + "/") : fname;
        item.insert_text = dir_part + item.label;
        item.detail = is_dir ? "Directory" : "File";
        item.origin = "Path";
        item.kind = CompletionKind::FilePath;
        item.score = *score + (is_dir ? 20 : 0);
        item.match_positions = std::move(pos);
        out.push_back(std::move(item));
    }
}

void completeSliderSnippets(const CursorContext& ctx, std::vector<CompletionItem>& out) {
    struct Snip {
        const char* label;
        const char* insert;
        const char* detail;
    };
    static constexpr Snip kSnips[] = {
        {"Slider (Int)", "\"Value\", 0, 100, 50>]", "AvsPmod integer user slider"},
        {"Slider (Float)", "\"Strength\", 0.0, 2.0, 1.0>]", "AvsPmod float user slider"},
        {"Slider (Mod Step)", "\"Radius\", 0, 32, 4 % 2>]", "AvsPmod stepped slider"},
        {"Separator", "separator=\"Section\">]", "AvsPmod slider group header"},
        {"Toggle Section", "MyFilter=1>]\n# filters\n[</MyFilter>]", "AvsPmod checkbox toggle"},
    };
    for (const auto& s : kSnips) {
        std::vector<std::size_t> pos;
        const auto sc = fuzzyScore(ctx.prefix, s.label, &pos);
        if (sc.has_value() || ctx.prefix.empty()) {
            out.push_back(CompletionItem{
                .label = s.label,
                .insert_text = s.insert,
                .detail = s.detail,
                .origin = "AvsPmod",
                .kind = CompletionKind::Snippet,
                .score = sc.value_or(0) + 100,
                .match_positions = std::move(pos),
            });
        }
    }
}

}  // namespace

std::optional<int> fuzzyScore(std::string_view pattern, std::string_view candidate,
                              std::vector<std::size_t>* out_positions) {
    if (out_positions != nullptr) {
        out_positions->clear();
    }
    if (pattern.empty()) {
        return 0;
    }
    if (pattern.size() > candidate.size()) {
        return std::nullopt;
    }

    int score = 0;
    std::size_t p_idx = 0;
    std::size_t prev_match = std::string_view::npos;
    bool exact_prefix = true;

    for (std::size_t c_idx = 0; c_idx < candidate.size() && p_idx < pattern.size(); ++c_idx) {
        const char pc = static_cast<char>(std::tolower(static_cast<unsigned char>(pattern[p_idx])));
        const char cc =
            static_cast<char>(std::tolower(static_cast<unsigned char>(candidate[c_idx])));
        if (pc == cc) {
            if (out_positions != nullptr) {
                out_positions->push_back(c_idx);
            }
            score += 15;
            if (c_idx != p_idx) {
                exact_prefix = false;
            }
            if (prev_match != std::string_view::npos && c_idx == prev_match + 1) {
                score += 22;  // contiguous bonus
            }
            if (isBoundary(candidate, c_idx)) {
                score += 35;  // CamelCase / start / underscore bonus
            }
            if (pattern[p_idx] == candidate[c_idx]) {
                score += 4;  // exact-case tie-break
            }
            prev_match = c_idx;
            ++p_idx;
        }
    }

    if (p_idx != pattern.size()) {
        if (out_positions != nullptr) {
            out_positions->clear();
        }
        return std::nullopt;
    }

    if (exact_prefix) {
        score += 120;
    }
    if (pattern.size() == candidate.size()) {
        score += 60;
    }
    // Slightly prefer concise identifiers over long prefixed aliases
    score -= static_cast<int>(candidate.size());
    return score;
}

void AutocompleteEngine::setCatalog(avs::PluginCatalog catalog) {
    std::scoped_lock lock(mutex_);
    catalog_ = std::move(catalog);
}

void AutocompleteEngine::mergeSignatures(std::span<const avs::FunctionSignature> signatures) {
    if (signatures.empty()) {
        return;
    }
    std::scoped_lock lock(mutex_);
    for (const auto& sig : signatures) {
        (void)catalog_.addSignature(sig);
    }
}

const avs::FunctionSignature* AutocompleteEngine::findFunctionLocked(
    std::string_view name, const ScriptAnalysis& analysis) const {
    const std::string low = toLowerAscii(name);
    for (const auto& fn : analysis.local_functions) {
        if (toLowerAscii(fn.name) == low) {
            return &fn;
        }
    }
    return catalog_.find(name);
}

CompletionResult AutocompleteEngine::complete(std::string_view script_utf8,
                                              std::size_t cursor_byte_offset,
                                              const std::filesystem::path& script_dir,
                                              std::size_t max_results) const {
    CompletionResult res;
    res.context = ScriptAnalyzer::analyzeCursor(script_utf8, cursor_byte_offset);
    if (res.context.kind == CursorKind::Comment) {
        return res;
    }

    if (res.context.kind == CursorKind::StringPath) {
        completeFilePaths(res.context, script_dir, res.items);
    } else if (res.context.kind == CursorKind::SliderTag) {
        completeSliderSnippets(res.context, res.items);
    } else {
        const auto analysis = ScriptAnalyzer::analyze(script_utf8);
        const bool is_oop = (res.context.kind == CursorKind::OopMember);

        std::scoped_lock lock(mutex_);

        // 1. Named parameters when inside FilterName(...) and not already typing value after '='
        if (!is_oop && res.context.active_call.has_value() &&
            res.context.active_call->active_named_param.empty()) {
            const auto& call = *res.context.active_call;
            if (const auto* sig = findFunctionLocked(call.callee_name, analysis)) {
                std::unordered_set<std::string> used;
                for (const auto& u : call.used_named_params) {
                    used.insert(toLowerAscii(u));
                }
                for (std::size_t pi = 0; pi < sig->params.size(); ++pi) {
                    const auto& param = sig->params[pi];
                    if (pi == 0 && call.is_oop_call && sig->acceptsLeadingClip()) {
                        continue;  // Leading clip is supplied implicitly by OOP chain
                    }
                    if (param.name.empty() || used.contains(toLowerAscii(param.name))) {
                        continue;
                    }
                    std::vector<std::size_t> pos;
                    const auto sc = fuzzyScore(res.context.prefix, param.name, &pos);
                    if (!sc.has_value()) {
                        continue;
                    }
                    res.items.push_back(CompletionItem{
                        .label = param.name + "=",
                        .insert_text = param.name + "=",
                        .detail = param.formatDisplay(),
                        .origin = sig->name + " param",
                        .kind = CompletionKind::NamedParam,
                        .score = *sc + 190,
                        .match_positions = std::move(pos),
                    });
                }
            }
        }

        // 2. Local variables (non-OOP)
        if (!is_oop) {
            for (const auto& var : analysis.variables) {
                std::vector<std::size_t> pos;
                const auto sc = fuzzyScore(res.context.prefix, var.name, &pos);
                if (!sc.has_value()) {
                    continue;
                }
                res.items.push_back(CompletionItem{
                    .label = var.name,
                    .insert_text = var.name,
                    .detail = std::string(avs::paramTypeName(var.inferred_type)),
                    .origin = var.is_global ? "Global Var" : "Local Var",
                    .kind = CompletionKind::Variable,
                    .score = *sc + 90,
                    .match_positions = std::move(pos),
                });
            }
        }

        // 3. Local script functions + PluginCatalog (plugins, internals, .avsi)
        auto add_fn = [&](const avs::FunctionSignature& sig) {
            std::vector<std::size_t> pos;
            const auto sc = fuzzyScore(res.context.prefix, sig.name, &pos);
            if (!sc.has_value()) {
                return;
            }
            int bonus = 0;
            if (is_oop) {
                bonus += sig.acceptsLeadingClip() ? 150 : -120;
            }
            CompletionKind kind = CompletionKind::Internal;
            std::string origin = "Internal";
            switch (sig.source) {
                case avs::FunctionSource::Plugin:
                    kind = CompletionKind::Plugin;
                    origin = "Plugin";
                    bonus += 10;
                    break;
                case avs::FunctionSource::AutoloadScript:
                    kind = CompletionKind::ScriptFunction;
                    origin = sig.origin_file.empty() ? "Autoload .avsi" : sig.origin_file;
                    bonus += 6;
                    break;
                case avs::FunctionSource::LocalScript:
                    kind = CompletionKind::ScriptFunction;
                    origin = "Local Function";
                    bonus += 40;
                    break;
                case avs::FunctionSource::Internal:
                    bonus += 16;
                    break;
            }
            res.items.push_back(CompletionItem{
                .label = sig.name,
                .insert_text = sig.name,
                .detail = sig.formatSignature(),
                .origin = std::move(origin),
                .kind = kind,
                .score = *sc + bonus,
                .match_positions = std::move(pos),
            });
        };

        std::unordered_set<std::string> local_names;
        for (const auto& fn : analysis.local_functions) {
            local_names.insert(toLowerAscii(fn.name));
            add_fn(fn);
        }
        for (const auto& sig : catalog_.all()) {
            if (!local_names.contains(toLowerAscii(sig.name))) {
                add_fn(sig);
            }
        }

        // 4. Language keywords (non-OOP)
        if (!is_oop) {
            for (const char* kw : kKeywords) {
                std::vector<std::size_t> pos;
                const auto sc = fuzzyScore(res.context.prefix, kw, &pos);
                if (!sc.has_value()) {
                    continue;
                }
                res.items.push_back(CompletionItem{
                    .label = kw,
                    .insert_text = kw,
                    .detail = "keyword",
                    .origin = "AviSynth+",
                    .kind = CompletionKind::Keyword,
                    .score = *sc - 10,
                    .match_positions = std::move(pos),
                });
            }
        }
    }

    std::stable_sort(res.items.begin(), res.items.end(), [](const CompletionItem& a,
                                                            const CompletionItem& b) {
        if (a.score != b.score) {
            return a.score > b.score;
        }
        return a.label < b.label;
    });

    if (res.items.size() > max_results) {
        res.items.resize(max_results);
    }
    return res;
}

std::optional<CalltipInfo> AutocompleteEngine::resolveCalltip(
    std::string_view script_utf8, std::size_t cursor_byte_offset) const {
    const auto ctx = ScriptAnalyzer::analyzeCursor(script_utf8, cursor_byte_offset);
    if (!ctx.active_call.has_value()) {
        return std::nullopt;
    }

    const auto analysis = ScriptAnalyzer::analyze(script_utf8);
    std::scoped_lock lock(mutex_);
    const auto* sig = findFunctionLocked(ctx.active_call->callee_name, analysis);
    if (sig == nullptr) {
        return std::nullopt;
    }

    CalltipInfo tip;
    tip.signature = *sig;
    tip.is_oop_call = ctx.active_call->is_oop_call;

    if (!ctx.active_call->active_named_param.empty()) {
        const std::string target = toLowerAscii(ctx.active_call->active_named_param);
        for (std::size_t i = 0; i < sig->params.size(); ++i) {
            if (toLowerAscii(sig->params[i].name) == target) {
                tip.active_param_index = static_cast<int>(i);
                return tip;
            }
        }
    }

    int pos_idx = ctx.active_call->active_arg_index;
    if (tip.is_oop_call && sig->acceptsLeadingClip()) {
        ++pos_idx;  // Implicit leading clip occupies parameter 0
    }
    if (pos_idx < static_cast<int>(sig->params.size())) {
        tip.active_param_index = pos_idx;
    } else if (!sig->params.empty() && sig->params.back().arity != avs::ParamArity::Single) {
        tip.active_param_index = static_cast<int>(sig->params.size()) - 1;
    }
    return tip;
}

std::optional<avs::FunctionSignature> AutocompleteEngine::findSignature(
    std::string_view name) const {
    std::scoped_lock lock(mutex_);
    if (const auto* sig = catalog_.find(name)) {
        return *sig;
    }
    return std::nullopt;
}

std::vector<avs::FunctionSignature> AutocompleteEngine::snapshotCatalog() const {
    std::scoped_lock lock(mutex_);
    return catalog_.all();
}

}  // namespace avsprism::engine
