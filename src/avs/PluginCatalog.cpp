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
                                                  std::string_view origin_file) {
    std::vector<FunctionSignature> results;
    std::size_t pos = 0;
    const std::size_t n = source_text.size();

    while (pos < n) {
        // Locate start of line
        const std::size_t line_start = pos;
        std::size_t line_end = source_text.find('\n', pos);
        if (line_end == std::string_view::npos) {
            line_end = n;
        }
        pos = (line_end < n) ? (line_end + 1) : n;

        std::string_view line = trimAscii(source_text.substr(line_start, line_end - line_start));
        if (line.size() < 9 || line.front() == '#') {
            continue;
        }
        if (toLowerAscii(line.substr(0, 8)) != "function" ||
            !std::isspace(static_cast<unsigned char>(line[8]))) {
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
            continue;
        }
        const std::size_t paren_open = cursor;
        const std::size_t paren_close = source_text.find(')', paren_open + 1);
        if (paren_close == std::string_view::npos) {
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

        FunctionSignature sig;
        sig.name = std::move(fn_name);
        sig.source = FunctionSource::AutoloadScript;
        sig.origin_file = std::string(origin_file);
        sig.params = parseAvsiParamList(cleaned);
        results.push_back(std::move(sig));
        pos = std::max(pos, paren_close + 1);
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
        // Prefer richer parameter info if existing had none.
        if (existing.params.empty() && !sig.params.empty()) {
            existing.params = std::move(sig.params);
            existing.raw_params = std::move(sig.raw_params);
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
    const auto u8_name = file_path.filename().u8string();
    const std::string origin(reinterpret_cast<const char*>(u8_name.data()), u8_name.size());
    for (auto& sig : parseAvsiFunctions(ss.str(), origin)) {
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

}  // namespace avsprism::avs
