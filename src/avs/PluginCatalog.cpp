#include "avs/PluginCatalog.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

namespace avsprism::avs {

namespace {

std::string toLowerAscii(std::string_view s) {
    std::string out(s.size(), '\0');
    std::transform(s.begin(), s.end(), out.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return out;
}

std::string_view trimAscii(std::string_view s) noexcept {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) {
        s.remove_prefix(1);
    }
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) {
        s.remove_suffix(1);
    }
    return s;
}

bool isIdentStart(char c) noexcept {
    const auto u = static_cast<unsigned char>(c);
    return std::isalpha(u) != 0 || c == '_';
}

bool isIdentChar(char c) noexcept {
    const auto u = static_cast<unsigned char>(c);
    return std::isalnum(u) != 0 || c == '_';
}

ParamType parseKeywordType(std::string_view kw) noexcept {
    const std::string low = toLowerAscii(kw);
    if (low == "clip") return ParamType::Clip;
    if (low == "int") return ParamType::Int;
    if (low == "float") return ParamType::Float;
    if (low == "string") return ParamType::String;
    if (low == "bool") return ParamType::Bool;
    if (low == "func") return ParamType::Func;
    if (low == "array") return ParamType::Array;
    return ParamType::Any;
}

std::vector<FunctionParam> parseAvsiParamList(std::string_view list_text) {
    std::vector<FunctionParam> params;
    std::size_t pos = 0;
    while (pos < list_text.size()) {
        std::size_t comma = list_text.find(',', pos);
        std::string_view item =
            trimAscii(comma == std::string_view::npos ? list_text.substr(pos)
                                                      : list_text.substr(pos, comma - pos));
        pos = (comma == std::string_view::npos) ? list_text.size() : (comma + 1);
        if (item.empty()) {
            continue;
        }

        FunctionParam param;
        // Tokenize item into optional type keyword + identifier (possibly quoted "name")
        std::vector<std::string_view> tokens;
        std::size_t i = 0;
        while (i < item.size()) {
            while (i < item.size() &&
                   (std::isspace(static_cast<unsigned char>(item[i])) || item[i] == '\\')) {
                ++i;
            }
            if (i >= item.size()) {
                break;
            }
            if (item[i] == '"') {
                const std::size_t end_q = item.find('"', i + 1);
                if (end_q == std::string_view::npos) {
                    break;
                }
                tokens.push_back(item.substr(i, end_q - i + 1));
                i = end_q + 1;
            } else {
                const std::size_t start = i;
                while (i < item.size() && !std::isspace(static_cast<unsigned char>(item[i])) &&
                       item[i] != '\\') {
                    ++i;
                }
                tokens.push_back(item.substr(start, i - start));
            }
        }
        if (tokens.empty()) {
            continue;
        }

        std::string_view name_tok;
        if (tokens.size() >= 2) {
            param.type = parseKeywordType(tokens[0]);
            name_tok = tokens[1];
        } else {
            param.type = ParamType::Any;
            name_tok = tokens[0];
        }

        if (name_tok.size() >= 2 && name_tok.front() == '"' && name_tok.back() == '"') {
            param.is_named = true;
            param.name = std::string(name_tok.substr(1, name_tok.size() - 2));
        } else {
            param.name = std::string(name_tok);
        }
        params.push_back(std::move(param));
    }
    return params;
}

bool isDocDividerLine(std::string_view text) noexcept {
    if (text.empty()) {
        return true;
    }
    for (char c : text) {
        const auto u = static_cast<unsigned char>(c);
        if (std::isspace(u) == 0 && c != '#' && c != '-' && c != '=' && c != '*' && c != '_' &&
            c != '~' && c != '/') {
            return false;
        }
    }
    return true;
}

std::string joinDocLines(const std::vector<std::string>& lines) {
    constexpr std::size_t kMaxDocLines = 8;
    const std::size_t start = lines.size() > kMaxDocLines ? (lines.size() - kMaxDocLines) : 0;
    std::string out;
    for (std::size_t i = start; i < lines.size(); ++i) {
        if (!out.empty()) {
            out.push_back('\n');
        }
        out += lines[i];
    }
    return out;
}

}  // namespace

std::string_view paramTypeName(ParamType type) noexcept {
    switch (type) {
        case ParamType::Any: return "val";
        case ParamType::Clip: return "clip";
        case ParamType::Int: return "int";
        case ParamType::Float: return "float";
        case ParamType::String: return "string";
        case ParamType::Bool: return "bool";
        case ParamType::Func: return "func";
        case ParamType::Array: return "array";
    }
    return "val";
}

std::string FunctionParam::formatDisplay() const {
    std::string out(paramTypeName(type));
    if (!name.empty()) {
        out.push_back(' ');
        if (is_named) {
            out.push_back('"');
            out += name;
            out.push_back('"');
        } else {
            out += name;
        }
    }
    if (arity == ParamArity::ZeroOrMore) {
        out += "...";
    } else if (arity == ParamArity::OneOrMore) {
        out += "+";
    }
    if (!default_value.empty()) {
        out += " = ";
        out += default_value;
    }
    return out;
}

bool FunctionSignature::acceptsLeadingClip() const noexcept {
    if (params.empty()) {
        return false;
    }
    return params[0].type == ParamType::Clip || params[0].type == ParamType::Any;
}

std::string FunctionSignature::formatSignature() const {
    std::string out = name;
    out.push_back('(');
    for (std::size_t i = 0; i < params.size(); ++i) {
        if (i > 0) {
            out += ", ";
        }
        out += params[i].formatDisplay();
    }
    out.push_back(')');
    return out;
}

std::vector<FunctionParam> parseAvsParamString(std::string_view raw_params) {
    std::vector<FunctionParam> params;
    std::size_t i = 0;
    const std::size_t n = raw_params.size();

    while (i < n) {
        if (std::isspace(static_cast<unsigned char>(raw_params[i]))) {
            ++i;
            continue;
        }

        FunctionParam param;
        if (raw_params[i] == '[') {
            const std::size_t close = raw_params.find(']', i + 1);
            if (close == std::string_view::npos) {
                break;
            }
            param.is_named = true;
            param.name = std::string(raw_params.substr(i + 1, close - i - 1));
            i = close + 1;
            if (i >= n) {
                break;
            }
        }

        const char type_ch = raw_params[i++];
        switch (type_ch) {
            case 'c': param.type = ParamType::Clip; break;
            case 'i': param.type = ParamType::Int; break;
            case 'f': param.type = ParamType::Float; break;
            case 's': param.type = ParamType::String; break;
            case 'b': param.type = ParamType::Bool; break;
            case 'n': param.type = ParamType::Func; break;
            case 'a': param.type = ParamType::Array; break;
            case '.': param.type = ParamType::Any; break;
            default: continue;
        }

        if (i < n) {
            if (raw_params[i] == '*') {
                param.arity = ParamArity::ZeroOrMore;
                ++i;
            } else if (raw_params[i] == '+') {
                param.arity = ParamArity::OneOrMore;
                ++i;
            }
        }

        params.push_back(std::move(param));
    }

    return params;
}

std::vector<FunctionSignature> parseAvsiFunctions(std::string_view source_text,
                                                  std::string_view origin_file,
                                                  const std::filesystem::path& origin_path) {
    std::vector<FunctionSignature> results;
    const std::size_t n = source_text.size();

    // Pre-index line start offsets so line/column calculation stays exact across multi-line headers
    std::vector<std::size_t> line_starts;
    line_starts.push_back(0);
    for (std::size_t i = 0; i < n; ++i) {
        if (source_text[i] == '\n') {
            line_starts.push_back(i + 1);
        }
    }

    const auto offsetToLineCol = [&](std::size_t offset) -> std::pair<int, int> {
        const auto it = std::upper_bound(line_starts.begin(), line_starts.end(), offset);
        const std::size_t idx = (it == line_starts.begin())
                                    ? 0
                                    : static_cast<std::size_t>(std::distance(line_starts.begin(), it) - 1);
        return {static_cast<int>(idx) + 1, static_cast<int>(offset - line_starts[idx]) + 1};
    };

    std::vector<std::string> pending_doc_lines;
    for (std::size_t line_idx = 0; line_idx < line_starts.size(); ++line_idx) {
        const std::size_t line_start = line_starts[line_idx];
        std::size_t line_end =
            (line_idx + 1 < line_starts.size()) ? (line_starts[line_idx + 1] - 1) : n;
        if (line_end > line_start && source_text[line_end - 1] == '\r') {
            --line_end;
        }

        const std::string_view line = trimAscii(source_text.substr(line_start, line_end - line_start));
        if (line.empty()) {
            pending_doc_lines.clear();
            continue;
        }
        if (line.front() == '#') {
            std::string_view comment = line;
            while (!comment.empty() && comment.front() == '#') {
                comment.remove_prefix(1);
            }
            comment = trimAscii(comment);
            if (!isDocDividerLine(comment)) {
                pending_doc_lines.emplace_back(comment);
            }
            continue;
        }

        if (line.size() < 9 || toLowerAscii(line.substr(0, 8)) != "function" ||
            !std::isspace(static_cast<unsigned char>(line[8]))) {
            pending_doc_lines.clear();
            continue;
        }

        std::size_t cursor = line_start;
        while (cursor < n && std::isspace(static_cast<unsigned char>(source_text[cursor]))) {
            ++cursor;
        }
        cursor += 8;  // skip "function"
        while (cursor < n && std::isspace(static_cast<unsigned char>(source_text[cursor]))) {
            ++cursor;
        }

        const std::size_t name_start = cursor;
        if (cursor >= n || !isIdentStart(source_text[cursor])) {
            pending_doc_lines.clear();
            continue;
        }
        while (cursor < n && isIdentChar(source_text[cursor])) {
            ++cursor;
        }
        std::string fn_name(source_text.substr(name_start, cursor - name_start));

        while (cursor < n && std::isspace(static_cast<unsigned char>(source_text[cursor]))) {
            ++cursor;
        }
        if (cursor >= n || source_text[cursor] != '(') {
            pending_doc_lines.clear();
            continue;
        }
        const std::size_t paren_open = cursor;
        const std::size_t paren_close = source_text.find(')', paren_open + 1);
        if (paren_close == std::string_view::npos) {
            pending_doc_lines.clear();
            continue;
        }

        // Strip inline comments inside multiline parameter list
        std::string cleaned;
        bool in_quote = false;
        for (std::size_t k = paren_open + 1; k < paren_close; ++k) {
            const char ch = source_text[k];
            if (ch == '"') {
                in_quote = !in_quote;
                cleaned.push_back(ch);
            } else if (!in_quote && ch == '#') {
                while (k < paren_close && source_text[k] != '\n') {
                    ++k;
                }
            } else if (ch == '\r' || ch == '\n') {
                cleaned.push_back(' ');
            } else {
                cleaned.push_back(ch);
            }
        }

        const auto [def_line, def_col] = offsetToLineCol(name_start);

        FunctionSignature sig;
        sig.name = std::move(fn_name);
        sig.source = FunctionSource::AutoloadScript;
        sig.origin_file = std::string(origin_file);
        sig.origin_path = origin_path;
        sig.definition_line = def_line;
        sig.definition_column = def_col;
        sig.doc_comment = joinDocLines(pending_doc_lines);
        sig.params = parseAvsiParamList(cleaned);
        results.push_back(std::move(sig));

        pending_doc_lines.clear();
        while (line_idx + 1 < line_starts.size() && line_starts[line_idx + 1] <= paren_close) {
            ++line_idx;
        }
    }

    return results;
}

void PluginCatalog::clear() noexcept {
    entries_.clear();
    name_index_.clear();
    internal_count_ = 0;
    plugin_count_ = 0;
    script_count_ = 0;
}

bool PluginCatalog::addOrUpdate(FunctionSignature sig) {
    if (sig.name.empty()) {
        return false;
    }
    const std::string key = toLowerAscii(sig.name);
    if (const auto it = name_index_.find(key); it != name_index_.end()) {
        auto& existing = entries_[it->second];
        const bool incoming_has_script_location =
            !sig.origin_path.empty() || sig.definition_line > 0;
        // Prefer richer parameter info if existing had none, or if an .avsi script scan
        // provides named parameters for a function previously indexed from $PluginFunctions$.
        if (existing.params.empty() && !sig.params.empty()) {
            existing.params = std::move(sig.params);
            if (!sig.raw_params.empty()) {
                existing.raw_params = std::move(sig.raw_params);
            }
        } else if (incoming_has_script_location && !sig.params.empty() &&
                   existing.source == FunctionSource::Plugin) {
            existing.params = std::move(sig.params);
        }
        if (incoming_has_script_location &&
            (existing.origin_path.empty() || existing.definition_line == 0)) {
            if (existing.source == FunctionSource::Plugin &&
                sig.source == FunctionSource::AutoloadScript) {
                if (plugin_count_ > 0) {
                    --plugin_count_;
                }
                ++script_count_;
                existing.source = FunctionSource::AutoloadScript;
            }
            if (!sig.origin_file.empty()) {
                existing.origin_file = std::move(sig.origin_file);
            }
            if (!sig.origin_path.empty()) {
                existing.origin_path = std::move(sig.origin_path);
            }
            if (sig.definition_line > 0) {
                existing.definition_line = sig.definition_line;
                existing.definition_column = sig.definition_column;
            }
        }
        if (existing.doc_comment.empty() && !sig.doc_comment.empty()) {
            existing.doc_comment = std::move(sig.doc_comment);
        }
        return false;
    }

    const std::size_t idx = entries_.size();
    switch (sig.source) {
        case FunctionSource::Internal: ++internal_count_; break;
        case FunctionSource::Plugin: ++plugin_count_; break;
        case FunctionSource::AutoloadScript:
        case FunctionSource::LocalScript: ++script_count_; break;
    }
    name_index_.emplace(key, idx);
    entries_.push_back(std::move(sig));
    return true;
}

void PluginCatalog::indexFunctionList(const AvsEnvironment& env,
                                      std::string_view space_separated_names, FunctionSource source,
                                      std::vector<FunctionSignature>* newly_added) {
    std::size_t pos = 0;
    const std::size_t n = space_separated_names.size();
    while (pos < n) {
        while (pos < n && std::isspace(static_cast<unsigned char>(space_separated_names[pos]))) {
            ++pos;
        }
        if (pos >= n) {
            break;
        }
        const std::size_t start = pos;
        while (pos < n && !std::isspace(static_cast<unsigned char>(space_separated_names[pos]))) {
            ++pos;
        }
        const std::string_view fn_name = space_separated_names.substr(start, pos - start);
        if (fn_name.empty()) {
            continue;
        }

        // Fast skip if already indexed
        if (name_index_.contains(toLowerAscii(fn_name))) {
            continue;
        }

        std::optional<std::string> raw_param;
        if (source == FunctionSource::Internal) {
            raw_param = env.getVarString("$InternalFunctions!" + std::string(fn_name) + "!Param$");
        }
        if (!raw_param.has_value()) {
            raw_param = env.getVarString("$Plugin!" + std::string(fn_name) + "!Param$");
        }

        FunctionSignature sig;
        sig.name = std::string(fn_name);
        sig.source = source;
        if (raw_param.has_value()) {
            sig.raw_params = std::move(*raw_param);
            sig.params = parseAvsParamString(sig.raw_params);
        }

        if (addOrUpdate(sig) && newly_added != nullptr) {
            newly_added->push_back(std::move(sig));
        }
    }
}

void PluginCatalog::populateFromEnvironment(const AvsEnvironment& env) {
    clear();

    // AviSynth+ defers plugin autoloading until the first function lookup or Invoke().
    (void)env.functionExists("__avsprism_trigger_autoload__");

    if (const auto internals = env.getVarString("$InternalFunctions$"); internals.has_value()) {
        indexFunctionList(env, *internals, FunctionSource::Internal, nullptr);
    }
    if (const auto plugins = env.getVarString("$PluginFunctions$"); plugins.has_value()) {
        indexFunctionList(env, *plugins, FunctionSource::Plugin, nullptr);
    }

    for (const auto& dir_str : env.listAutoloadDirs()) {
        std::error_code ec;
        const std::filesystem::path dir(
            std::u8string(reinterpret_cast<const char8_t*>(dir_str.data()), dir_str.size()));
        if (!std::filesystem::exists(dir, ec) || !std::filesystem::is_directory(dir, ec)) {
            continue;
        }
        for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
            if (!entry.is_regular_file(ec)) {
                continue;
            }
            if (toLowerAscii(entry.path().extension().string()) == ".avsi") {
                scanAvsiFile(entry.path());
            }
        }
    }
}

std::vector<FunctionSignature> PluginCatalog::mergeFromEnvironment(const AvsEnvironment& env) {
    std::vector<FunctionSignature> added;
    if (const auto plugins = env.getVarString("$PluginFunctions$"); plugins.has_value()) {
        indexFunctionList(env, *plugins, FunctionSource::Plugin, &added);
    }
    return added;
}

void PluginCatalog::scanAvsiFile(const std::filesystem::path& file_path) {
    std::ifstream in(file_path, std::ios::binary);
    if (!in) {
        return;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    std::filesystem::path normalized = file_path;
    normalized.make_preferred();
    const auto u8_name = normalized.filename().u8string();
    const std::string origin(reinterpret_cast<const char*>(u8_name.data()), u8_name.size());
    for (auto& sig : parseAvsiFunctions(ss.str(), origin, normalized)) {
        (void)addOrUpdate(std::move(sig));
    }
}

const FunctionSignature* PluginCatalog::find(std::string_view name) const noexcept {
    const auto it = name_index_.find(toLowerAscii(name));
    if (it == name_index_.end()) {
        return nullptr;
    }
    return &entries_[it->second];
}

bool isDocDividerLine(std::string_view text) noexcept {
    if (text.empty()) {
        return true;
    }
    for (char c : text) {
        const auto u = static_cast<unsigned char>(c);
        if (std::isspace(u) == 0 && c != '#' && c != '-' && c != '=' && c != '*' && c != '_' &&
            c != '~' && c != '/') {
            return false;
        }
    }
    return true;
}

std::string joinDocLines(const std::vector<std::string>& lines) {
    constexpr std::size_t kMaxDocLines = 8;
    const std::size_t start = lines.size() > kMaxDocLines ? (lines.size() - kMaxDocLines) : 0;
    std::string out;
    for (std::size_t i = start; i < lines.size(); ++i) {
        if (!out.empty()) {
            out.push_back('\n');
        }
        out += lines[i];
    }
    return out;
}

}  // namespace avsprism::avs
