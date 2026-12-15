#include "engine/ExtensionTemplates.h"

#include <algorithm>
#include <cctype>
#include <system_error>

namespace avsprism::engine {

namespace {

std::string pathToUtf8(const std::filesystem::path& p) {
    const auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

std::filesystem::path utf8ToPath(std::string_view s) {
    return std::filesystem::path(
        std::u8string(reinterpret_cast<const char8_t*>(s.data()), s.size()));
}

char toLowerAscii(char c) noexcept {
    return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
}

std::string normalizeLineEndings(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\r') {
            if (i + 1 < text.size() && text[i + 1] == '\n') {
                ++i;
            }
            out.push_back('\n');
        } else {
            out.push_back(text[i]);
        }
    }
    return out;
}

std::filesystem::path normalizeWindowsDriveCase(const std::filesystem::path& p) {
    std::string s = pathToUtf8(p);
    if (s.size() >= 2 && std::isalpha(static_cast<unsigned char>(s[0])) != 0 && s[1] == ':') {
        s[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(s[0])));
    }
    return utf8ToPath(s);
}

std::string formatPathValue(const std::filesystem::path& file_path,
                            const std::filesystem::path& script_dir, bool want_relative,
                            bool already_quoted) {
    std::filesystem::path chosen = file_path;
    if (want_relative) {
        if (script_dir.empty()) {
            chosen = file_path.filename();
        } else {
            const auto norm_file = normalizeWindowsDriveCase(file_path.lexically_normal());
            const auto norm_dir = normalizeWindowsDriveCase(script_dir.lexically_normal());
            const auto rel = norm_file.lexically_relative(norm_dir);
            if (!rel.empty() && rel != "." && !rel.is_absolute()) {
                chosen = rel;
            }
        }
    }
    chosen.make_preferred();
    const std::string utf8 = pathToUtf8(chosen);
    if (already_quoted) {
        return utf8;
    }
    std::string quoted;
    quoted.reserve(utf8.size() + 2);
    quoted.push_back('"');
    quoted.append(utf8);
    quoted.push_back('"');
    return quoted;
}

bool isValidExtensionGlobPattern(std::string_view inner) noexcept {
    if (inner.empty()) {
        return false;
    }
    bool has_dot = false;
    for (std::size_t idx = 0; idx < inner.size(); ++idx) {
        const char c = inner[idx];
        if (c == '\r' || c == '\n' || c == '(' || c == ')' || c == ',' || c == ';' || c == '=' ||
            c == ':' || c == '&' || c == '|' || c == '"' || c == '#') {
            return false;
        }
        if (c == '?' && idx > 0 && idx + 1 < inner.size() && inner[idx - 1] == ' ' &&
            inner[idx + 1] == ' ') {
            return false;
        }
        if (c == '.') {
            has_dot = true;
        }
    }
    return has_dot;
}

bool hasWildcards(std::string_view sv) noexcept {
    return sv.find('*') != std::string_view::npos || sv.find('?') != std::string_view::npos;
}

std::filesystem::path resolveExtensionGlob(const std::filesystem::path& base_file,
                                           std::string_view pattern, bool search_filesystem,
                                           bool& unmatched_glob) {
    const std::filesystem::path dir = base_file.parent_path();
    const std::string stem = pathToUtf8(base_file.stem());
    const std::string target_name = stem + std::string(pattern);
    const bool wildcard = hasWildcards(pattern);

    if (search_filesystem && !dir.empty()) {
        std::error_code ec;
        if (!wildcard) {
            return dir / utf8ToPath(target_name);
        }

        std::vector<std::filesystem::path> matches;
        for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
            if (ec) {
                break;
            }
            std::error_code file_ec;
            if (!entry.is_regular_file(file_ec) || file_ec) {
                continue;
            }
            const std::string name = pathToUtf8(entry.path().filename());
            if (matchWildcardCaseInsensitive(target_name, name)) {
                matches.push_back(entry.path());
            }
        }
        if (!matches.empty()) {
            std::sort(matches.begin(), matches.end(), [](const auto& a, const auto& b) {
                const std::string sa = pathToUtf8(a.filename());
                const std::string sb = pathToUtf8(b.filename());
                const std::size_t n = std::min(sa.size(), sb.size());
                for (std::size_t i = 0; i < n; ++i) {
                    const char la = toLowerAscii(sa[i]);
                    const char lb = toLowerAscii(sb[i]);
                    if (la != lb) {
                        return la < lb;
                    }
                }
                if (sa.size() != sb.size()) {
                    return sa.size() < sb.size();
                }
                return sa < sb;
            });
            return matches.front();
        }
        unmatched_glob = true;
    }

    return dir.empty() ? utf8ToPath(target_name) : (dir / utf8ToPath(target_name));
}

bool isWhitespaceOnly(std::string_view sv) noexcept {
    for (char c : sv) {
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n') {
            return false;
        }
    }
    return true;
}

bool isInlineExpressionContinuation(std::string_view script, std::size_t offset) noexcept {
    std::size_t line_start = offset;
    while (line_start > 0 && script[line_start - 1] != '\n') {
        --line_start;
    }
    std::size_t p = offset;
    while (p > line_start && (script[p - 1] == ' ' || script[p - 1] == '\t')) {
        --p;
    }
    if (p == line_start) {
        return false;
    }
    const char prev = script[p - 1];
    return prev == '=' || prev == '(' || prev == ',' || prev == '+' || prev == '*';
}

}  // namespace

bool matchWildcardCaseInsensitive(std::string_view pattern, std::string_view text) noexcept {
    std::size_t pi = 0;
    std::size_t ti = 0;
    std::size_t star_pi = std::string_view::npos;
    std::size_t star_ti = 0;

    while (ti < text.size()) {
        if (pi < pattern.size() &&
            (pattern[pi] == '?' || toLowerAscii(pattern[pi]) == toLowerAscii(text[ti]))) {
            ++pi;
            ++ti;
        } else if (pi < pattern.size() && pattern[pi] == '*') {
            star_pi = pi++;
            star_ti = ti;
        } else if (star_pi != std::string_view::npos) {
            pi = star_pi + 1;
            ti = ++star_ti;
        } else {
            return false;
        }
    }
    while (pi < pattern.size() && pattern[pi] == '*') {
        ++pi;
    }
    return pi == pattern.size();
}

TemplateExpandResult expandExtensionTemplate(std::string_view tmpl,
                                             const TemplateExpandOptions& options) {
    TemplateExpandResult res;
    const std::string norm = normalizeLineEndings(tmpl);
    const std::string_view sv(norm);
    std::string out;
    out.reserve(sv.size() + 64);

    std::size_t i = 0;
    while (i < sv.size()) {
        // Preserve AvsPmod slider tags [<...>] untouched.
        if (i + 1 < sv.size() && sv[i] == '[' && sv[i + 1] == '<') {
            const std::size_t close = sv.find(">]", i + 2);
            if (close != std::string_view::npos) {
                out.append(sv.substr(i, (close + 2) - i));
                i = close + 2;
                continue;
            }
        }

        // Relative filename token: [***]
        if (i + 5 <= sv.size() && sv.substr(i, 5) == "[***]") {
            const bool quoted = (i > 0 && sv[i - 1] == '"' && i + 5 < sv.size() && sv[i + 5] == '"');
            out.append(formatPathValue(options.file_path, options.script_dir,
                                       /*want_relative=*/true, quoted));
            i += 5;
            continue;
        }

        // Full filename token: ***
        if (i + 3 <= sv.size() && sv.substr(i, 3) == "***") {
            const bool quoted = (i > 0 && sv[i - 1] == '"' && i + 3 < sv.size() && sv[i + 3] == '"');
            out.append(formatPathValue(options.file_path, options.script_dir,
                                       /*want_relative=*/false, quoted));
            i += 3;
            continue;
        }

        // Relative extension-replace glob form: [>pattern<]
        if (i + 2 < sv.size() && sv[i] == '[' && sv[i + 1] == '>') {
            const std::size_t close = sv.find("<]", i + 2);
            if (close != std::string_view::npos) {
                const std::string_view inner = sv.substr(i + 2, close - (i + 2));
                if (isValidExtensionGlobPattern(inner)) {
                    const std::size_t end_pos = close + 2;
                    const bool quoted =
                        (i > 0 && sv[i - 1] == '"' && end_pos < sv.size() && sv[end_pos] == '"');
                    const auto resolved = resolveExtensionGlob(
                        options.file_path, inner, options.search_filesystem, res.had_unmatched_glob);
                    out.append(formatPathValue(resolved, options.script_dir,
                                               /*want_relative=*/true, quoted));
                    i = end_pos;
                    continue;
                }
            }
        }

        // Extension-replace glob form: >pattern< or >[pattern]<
        if (sv[i] == '>') {
            const std::size_t close = sv.find('<', i + 1);
            if (close != std::string_view::npos) {
                std::string_view inner = sv.substr(i + 1, close - (i + 1));
                bool want_relative = false;
                if (inner.size() >= 3 && inner.front() == '[' && inner.back() == ']') {
                    want_relative = true;
                    inner = inner.substr(1, inner.size() - 2);
                }
                if (isValidExtensionGlobPattern(inner)) {
                    const std::size_t end_pos = close + 1;
                    const bool quoted =
                        (i > 0 && sv[i - 1] == '"' && end_pos < sv.size() && sv[end_pos] == '"');
                    const auto resolved = resolveExtensionGlob(
                        options.file_path, inner, options.search_filesystem, res.had_unmatched_glob);
                    out.append(formatPathValue(resolved, options.script_dir, want_relative, quoted));
                    i = end_pos;
                    continue;
                }
            }
        }

        out.push_back(sv[i]);
        ++i;
    }

    res.expanded_text = std::move(out);
    return res;
}

TemplateExpandResult expandTemplateForFile(const ExtensionTemplateSet& templates,
                                           const TemplateExpandOptions& options) {
    if (const auto* entry = templates.resolveForPath(options.file_path)) {
        auto res = expandExtensionTemplate(entry->tmpl, options);
        res.matched_extension = entry->extension;
        res.used_default_fallback = (entry->extension == "*");
        return res;
    }
    auto res = expandExtensionTemplate("DirectShowSource(***)", options);
    res.matched_extension = "*";
    res.used_default_fallback = true;
    return res;
}

TemplateInsertResult insertTemplateIntoScript(std::string_view current_script,
                                              std::size_t insert_offset,
                                              std::string_view expanded_text) {
    const std::string clean_insert = normalizeLineEndings(expanded_text);
    if (isWhitespaceOnly(current_script)) {
        std::string out = clean_insert;
        if (!out.empty() && out.back() != '\n') {
            out.push_back('\n');
        }
        return TemplateInsertResult{out, out.size()};
    }

    const std::size_t off = std::min(insert_offset, current_script.size());
    const bool at_line_start = (off == 0 || current_script[off - 1] == '\n');
    const bool inline_expr = !at_line_start && isInlineExpressionContinuation(current_script, off);
    const bool need_leading_nl = !at_line_start && !inline_expr;
    const bool has_trailing_nl_in_insert = (!clean_insert.empty() && clean_insert.back() == '\n');
    const bool next_is_nl =
        (off < current_script.size() && (current_script[off] == '\n' || current_script[off] == '\r'));
    const bool need_trailing_nl = !inline_expr && !has_trailing_nl_in_insert && !next_is_nl;

    std::string out;
    out.reserve(current_script.size() + clean_insert.size() + 2);
    out.append(current_script.substr(0, off));
    if (need_leading_nl) {
        out.push_back('\n');
    }
    out.append(clean_insert);
    if (need_trailing_nl) {
        out.push_back('\n');
    }
    const std::size_t caret = out.size();
    out.append(current_script.substr(off));
    return TemplateInsertResult{std::move(out), caret};
}

}  // namespace avsprism::engine
