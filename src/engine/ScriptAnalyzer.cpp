#include "engine/ScriptAnalyzer.h"

#include <algorithm>
#include <cctype>
#include <unordered_set>

namespace avsprism::engine {

namespace {

bool isIdentStart(char c) noexcept {
    const auto u = static_cast<unsigned char>(c);
    return std::isalpha(u) != 0 || c == '_';
}

bool isIdentChar(char c) noexcept {
    const auto u = static_cast<unsigned char>(c);
    return std::isalnum(u) != 0 || c == '_';
}

std::string toLowerAscii(std::string_view s) {
    std::string out(s.size(), '\0');
    std::transform(s.begin(), s.end(), out.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return out;
}

bool isPathTakingFunction(std::string_view callee) {
    const std::string low = toLowerAscii(callee);
    return low == "loadplugin" || low == "loadcplugin" || low == "load_stdcall_plugin" ||
           low == "import" || low == "addautoloaddir" || low.ends_with("source") ||
           low.ends_with("reader") || low == "imagesource" || low == "avisource" ||
           low == "directshowsource" || low == "ffvideosource" || low == "ffaudiosource" ||
           low == "lwlibavvideosource" || low == "lsmashvideosource" || low == "dgsource";
}

avs::ParamType inferRhsType(std::string_view rhs) noexcept {
    while (!rhs.empty() && std::isspace(static_cast<unsigned char>(rhs.front()))) {
        rhs.remove_prefix(1);
    }
    if (rhs.empty()) {
        return avs::ParamType::Any;
    }
    if (rhs.front() == '"' || (rhs.size() >= 2 && (rhs[0] == 'e' || rhs[0] == 'E') && rhs[1] == '"')) {
        return avs::ParamType::String;
    }
    const std::string low = toLowerAscii(rhs.substr(0, std::min<std::size_t>(rhs.size(), 6)));
    if (low.starts_with("true") || low.starts_with("false")) {
        return avs::ParamType::Bool;
    }
    if (std::isdigit(static_cast<unsigned char>(rhs.front())) || rhs.front() == '-' ||
        rhs.front() == '+' || rhs.front() == '$') {
        if (rhs.front() == '$') {
            return avs::ParamType::Int;
        }
        bool has_dot_or_exp = false;
        std::size_t i = (rhs.front() == '-' || rhs.front() == '+') ? 1 : 0;
        while (i < rhs.size() && (std::isdigit(static_cast<unsigned char>(rhs[i])) ||
                                  rhs[i] == '.' || rhs[i] == 'e' || rhs[i] == 'E')) {
            if (rhs[i] == '.' || rhs[i] == 'e' || rhs[i] == 'E') {
                has_dot_or_exp = true;
            }
            ++i;
        }
        return has_dot_or_exp ? avs::ParamType::Float : avs::ParamType::Int;
    }
    if (rhs.find('(') != std::string_view::npos) {
        return avs::ParamType::Clip;
    }
    return avs::ParamType::Any;
}

struct OpenCallFrame {
    std::string callee;
    bool is_oop = false;
    int arg_index = 0;
    std::size_t arg_start = 0;
    std::vector<std::string> used_named;
};

void recordNamedArgFromSlice(std::string_view slice, std::vector<std::string>& used_named,
                             std::string* out_active_name) {
    // Look for top-level "ident = ..."
    std::size_t i = 0;
    while (i < slice.size() && std::isspace(static_cast<unsigned char>(slice[i]))) {
        ++i;
    }
    const std::size_t id_start = i;
    if (i < slice.size() && isIdentStart(slice[i])) {
        while (i < slice.size() && isIdentChar(slice[i])) {
            ++i;
        }
        const std::string_view ident = slice.substr(id_start, i - id_start);
        while (i < slice.size() && std::isspace(static_cast<unsigned char>(slice[i]))) {
            ++i;
        }
        if (i < slice.size() && slice[i] == '=' && (i + 1 >= slice.size() || slice[i + 1] != '=')) {
            if (out_active_name != nullptr) {
                *out_active_name = std::string(ident);
            } else {
                used_named.emplace_back(ident);
            }
        }
    }
}

}  // namespace

ScriptAnalysis ScriptAnalyzer::analyze(std::string_view script_utf8) {
    ScriptAnalysis result;
    result.local_functions = avs::parseAvsiFunctions(script_utf8, "<script>");
    for (auto& fn : result.local_functions) {
        fn.source = avs::FunctionSource::LocalScript;
    }

    std::unordered_set<std::string> seen_vars;
    std::size_t pos = 0;
    int line_no = 1;
    const std::size_t n = script_utf8.size();

    while (pos < n) {
        const std::size_t line_start = pos;
        std::size_t line_end = script_utf8.find('\n', pos);
        if (line_end == std::string_view::npos) {
            line_end = n;
        }
        pos = (line_end < n) ? (line_end + 1) : n;

        std::string_view line = script_utf8.substr(line_start, line_end - line_start);
        while (!line.empty() && std::isspace(static_cast<unsigned char>(line.front()))) {
            line.remove_prefix(1);
        }
        if (line.empty() || line.front() == '#') {
            ++line_no;
            continue;
        }

        // Check LoadPlugin / LoadCPlugin / Import string paths (allowing optional whitespace before '(')
        const std::string line_low = toLowerAscii(line);
        const std::size_t line_trimmed_offset =
            static_cast<std::size_t>(line.data() - script_utf8.data());
        const auto extract_directive = [&](std::string_view keyword,
                                           std::vector<std::string>& dest,
                                           std::vector<ImportDirective>* directives) {
            if (!line_low.starts_with(keyword)) {
                return;
            }
            std::size_t after_kw = keyword.size();
            while (after_kw < line.size() &&
                   std::isspace(static_cast<unsigned char>(line[after_kw]))) {
                ++after_kw;
            }
            if (after_kw >= line.size() || line[after_kw] != '(') {
                return;
            }
            const auto q1 = line.find('"', after_kw + 1);
            if (q1 == std::string_view::npos) {
                return;
            }
            const auto q2 = line.find('"', q1 + 1);
            if (q2 != std::string_view::npos && q2 > q1 + 1) {
                std::string raw(line.substr(q1 + 1, q2 - q1 - 1));
                if (directives != nullptr) {
                    directives->push_back(ImportDirective{
                        .raw_path = raw,
                        .line = line_no,
                        .path_start = line_trimmed_offset + q1 + 1,
                        .path_end = line_trimmed_offset + q2,
                    });
                }
                dest.push_back(std::move(raw));
            }
        };
        extract_directive("loadplugin", result.load_plugin_paths, nullptr);
        extract_directive("loadcplugin", result.load_plugin_paths, nullptr);
        extract_directive("import", result.import_paths, &result.import_directives);

        // Check variable assignment: [global] ident = expr
        bool is_global = false;
        std::string_view scan = line;
        if (line_low.starts_with("global") && scan.size() > 6 &&
            std::isspace(static_cast<unsigned char>(scan[6]))) {
            is_global = true;
            scan.remove_prefix(6);
            while (!scan.empty() && std::isspace(static_cast<unsigned char>(scan.front()))) {
                scan.remove_prefix(1);
            }
        }

        if (!scan.empty() && isIdentStart(scan.front())) {
            std::size_t i = 0;
            while (i < scan.size() && isIdentChar(scan[i])) {
                ++i;
            }
            const std::string_view var_name = scan.substr(0, i);
            const std::string var_low = toLowerAscii(var_name);
            if (var_low != "function" && var_low != "return" && var_low != "if" &&
                var_low != "while" && var_low != "for") {
                while (i < scan.size() && std::isspace(static_cast<unsigned char>(scan[i]))) {
                    ++i;
                }
                if (i < scan.size() && scan[i] == '=' &&
                    (i + 1 >= scan.size() || scan[i + 1] != '=')) {
                    if (seen_vars.insert(var_low).second) {
                        const int var_col =
                            static_cast<int>(var_name.data() - (script_utf8.data() + line_start)) + 1;
                        result.variables.push_back(LocalVariable{
                            .name = std::string(var_name),
                            .inferred_type = inferRhsType(scan.substr(i + 1)),
                            .line = line_no,
                            .column = var_col,
                            .is_global = is_global,
                        });
                    }
                }
            }
        }

        ++line_no;
    }

    return result;
}

CursorContext ScriptAnalyzer::analyzeCursor(std::string_view script_utf8,
                                            std::size_t cursor_byte_offset) {
    const std::size_t limit = std::min(cursor_byte_offset, script_utf8.size());
    CursorContext ctx;
    ctx.replace_start = limit;
    ctx.replace_end = limit;

    bool in_line_comment = false;
    bool in_block_comment = false;
    int nested_comment_depth = 0;
    bool in_string = false;
    bool in_triple_string = false;
    bool string_escaped = false;
    std::size_t string_content_start = 0;
    bool in_slider_tag = false;
    std::size_t slider_start = 0;

    std::vector<OpenCallFrame> call_stack;
    std::string last_ident;
    bool prev_was_dot = false;
    bool last_ident_had_dot = false;

    std::size_t i = 0;
    while (i < limit) {
        const char ch = script_utf8[i];

        if (in_line_comment) {
            if (ch == '\n') {
                in_line_comment = false;
            }
            ++i;
            continue;
        }
        if (in_block_comment) {
            if (ch == '*' && i + 1 < limit && script_utf8[i + 1] == '/') {
                in_block_comment = false;
                i += 2;
                continue;
            }
            ++i;
            continue;
        }
        if (nested_comment_depth > 0) {
            if (ch == '[' && i + 1 < limit && script_utf8[i + 1] == '*') {
                ++nested_comment_depth;
                i += 2;
                continue;
            }
            if (ch == '*' && i + 1 < limit && script_utf8[i + 1] == ']') {
                --nested_comment_depth;
                i += 2;
                continue;
            }
            ++i;
            continue;
        }
        if (in_triple_string) {
            if (ch == '"' && i + 2 < limit && script_utf8[i + 1] == '"' &&
                script_utf8[i + 2] == '"') {
                in_triple_string = false;
                i += 3;
                continue;
            }
            ++i;
            continue;
        }
        if (in_string) {
            if (string_escaped && ch == '\\' && i + 1 < limit) {
                i += 2;
                continue;
            }
            if (ch == '"') {
                in_string = false;
                string_escaped = false;
            }
            ++i;
            continue;
        }
        if (in_slider_tag) {
            if (ch == '>' && i + 1 < limit && script_utf8[i + 1] == ']') {
                in_slider_tag = false;
                i += 2;
                continue;
            }
            ++i;
            continue;
        }

        // Start of comment / slider / string
        if (ch == '#') {
            in_line_comment = true;
            ++i;
            continue;
        }
        if (ch == '/' && i + 1 < limit && script_utf8[i + 1] == '*') {
            in_block_comment = true;
            i += 2;
            continue;
        }
        if (ch == '[' && i + 1 < limit && script_utf8[i + 1] == '*') {
            nested_comment_depth = 1;
            i += 2;
            continue;
        }
        if (ch == '[' && i + 1 < limit && script_utf8[i + 1] == '<') {
            in_slider_tag = true;
            slider_start = i + 2;
            i += 2;
            continue;
        }
        if (ch == '"') {
            if (i + 2 < limit && script_utf8[i + 1] == '"' && script_utf8[i + 2] == '"') {
                in_triple_string = true;
                string_content_start = i + 3;
                i += 3;
            } else {
                in_string = true;
                string_escaped = (i > 0 && (script_utf8[i - 1] == 'e' || script_utf8[i - 1] == 'E'));
                string_content_start = i + 1;
                ++i;
            }
            continue;
        }

        if (isIdentStart(ch)) {
            const std::size_t start = i;
            while (i < limit && isIdentChar(script_utf8[i])) {
                ++i;
            }
            last_ident = std::string(script_utf8.substr(start, i - start));
            last_ident_had_dot = prev_was_dot;
            prev_was_dot = false;
            continue;
        }

        if (ch == '.') {
            prev_was_dot = true;
            last_ident.clear();
            ++i;
            continue;
        }

        if (ch == '(') {
            call_stack.push_back(OpenCallFrame{
                .callee = last_ident,
                .is_oop = last_ident_had_dot,
                .arg_index = 0,
                .arg_start = i + 1,
            });
            last_ident.clear();
            prev_was_dot = false;
            last_ident_had_dot = false;
            ++i;
            continue;
        }

        if (ch == ',' && !call_stack.empty()) {
            auto& top = call_stack.back();
            recordNamedArgFromSlice(script_utf8.substr(top.arg_start, i - top.arg_start),
                                    top.used_named, nullptr);
            ++top.arg_index;
            top.arg_start = i + 1;
            last_ident.clear();
            prev_was_dot = false;
            ++i;
            continue;
        }

        if (ch == ')' && !call_stack.empty()) {
            call_stack.pop_back();
            last_ident.clear();
            prev_was_dot = false;
            ++i;
            continue;
        }

        if (!std::isspace(static_cast<unsigned char>(ch))) {
            last_ident.clear();
            prev_was_dot = false;
            last_ident_had_dot = false;
        }
        ++i;
    }

    // Build active call context if inside any function call
    if (!call_stack.empty()) {
        const auto& top = call_stack.back();
        if (!top.callee.empty()) {
            ScriptCallContext call;
            call.callee_name = top.callee;
            call.is_oop_call = top.is_oop;
            call.active_arg_index = top.arg_index;
            call.used_named_params = top.used_named;
            recordNamedArgFromSlice(script_utf8.substr(top.arg_start, limit - top.arg_start),
                                    call.used_named_params, &call.active_named_param);
            ctx.active_call = std::move(call);
        }
    }

    if (in_line_comment || in_block_comment || nested_comment_depth > 0) {
        ctx.kind = CursorKind::Comment;
        return ctx;
    }

    if (in_slider_tag) {
        ctx.kind = CursorKind::SliderTag;
        ctx.replace_start = slider_start;
        ctx.replace_end = limit;
        if (limit + 1 < script_utf8.size() && script_utf8[limit] == '>' &&
            script_utf8[limit + 1] == ']') {
            ctx.replace_end = limit + 2;
        }
        ctx.prefix = std::string(script_utf8.substr(slider_start, limit - slider_start));
        return ctx;
    }

    if (in_string || in_triple_string) {
        if (ctx.active_call.has_value() && isPathTakingFunction(ctx.active_call->callee_name)) {
            ctx.kind = CursorKind::StringPath;
            ctx.string_callee = ctx.active_call->callee_name;
            ctx.replace_start = string_content_start;
            ctx.replace_end = limit;
            ctx.prefix =
                std::string(script_utf8.substr(string_content_start, limit - string_content_start));
        } else {
            ctx.kind = CursorKind::Comment;  // Suppress identifier popup inside non-path strings
        }
        return ctx;
    }

    // Extract identifier prefix directly before cursor (and full token end for mid-word replace)
    std::size_t tok_start = limit;
    while (tok_start > 0 && isIdentChar(script_utf8[tok_start - 1])) {
        --tok_start;
    }
    std::size_t tok_end = limit;
    while (tok_end < script_utf8.size() && isIdentChar(script_utf8[tok_end])) {
        ++tok_end;
    }
    ctx.replace_start = tok_start;
    ctx.replace_end = tok_end;
    ctx.prefix = std::string(script_utf8.substr(tok_start, limit - tok_start));

    // Never trigger autocomplete on numeric literals (e.g. "1280", "0.5")
    if (!ctx.prefix.empty() && std::isdigit(static_cast<unsigned char>(ctx.prefix.front())) != 0) {
        ctx.kind = CursorKind::Comment;
        return ctx;
    }

    // Check whether identifier follows '.' (OOP chain vs floating-point literal like "1.")
    std::size_t before = tok_start;
    while (before > 0 && std::isspace(static_cast<unsigned char>(script_utf8[before - 1]))) {
        --before;
    }
    if (before > 0 && script_utf8[before - 1] == '.') {
        std::size_t lhs = before - 1;
        while (lhs > 0 && std::isspace(static_cast<unsigned char>(script_utf8[lhs - 1]))) {
            --lhs;
        }
        // If '.' follows a numeric literal (e.g. "1." or "0."), suppress OOP completion
        if (lhs > 0 && std::isdigit(static_cast<unsigned char>(script_utf8[lhs - 1])) != 0) {
            std::size_t num_start = lhs;
            while (num_start > 0 && isIdentChar(script_utf8[num_start - 1])) {
                --num_start;
            }
            if (std::isdigit(static_cast<unsigned char>(script_utf8[num_start])) != 0) {
                ctx.kind = CursorKind::Comment;
                return ctx;
            }
        }
        ctx.kind = CursorKind::OopMember;
    } else {
        ctx.kind = CursorKind::Identifier;
    }
    return ctx;
}

}  // namespace avsprism::engine
