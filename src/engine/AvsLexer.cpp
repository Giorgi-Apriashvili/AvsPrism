#include "engine/AvsLexer.h"

#include <algorithm>
#include <array>
#include <cctype>

namespace avsprism::engine {

namespace {

std::string toLowerAscii(std::string_view s) {
    std::string out(s.size(), '\0');
    std::transform(s.begin(), s.end(), out.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return out;
}

bool isIdentStart(char c) noexcept {
    const auto u = static_cast<unsigned char>(c);
    return std::isalpha(u) != 0 || c == '_';
}

bool isIdentChar(char c) noexcept {
    const auto u = static_cast<unsigned char>(c);
    return std::isalnum(u) != 0 || c == '_';
}

bool isKeyword(std::string_view lower_ident) noexcept {
    static constexpr std::array<std::string_view, 13> kWords = {
        "function", "return", "global", "try",  "catch", "if",   "else",
        "while",    "for",    "true",   "false","last",  "clip",
    };
    return std::find(kWords.begin(), kWords.end(), lower_ident) != kWords.end();
}

}  // namespace

void AvsLexer::setCatalogFunctions(const std::vector<avs::FunctionSignature>& signatures) {
    symbol_styles_.clear();
    symbol_styles_.reserve(signatures.size());
    for (const auto& sig : signatures) {
        AvsStyleId st = AvsStyleId::InternalFilter;
        switch (sig.source) {
            case avs::FunctionSource::Internal: st = AvsStyleId::InternalFilter; break;
            case avs::FunctionSource::Plugin: st = AvsStyleId::PluginFilter; break;
            case avs::FunctionSource::AutoloadScript:
            case avs::FunctionSource::LocalScript: st = AvsStyleId::ScriptFunction; break;
        }
        symbol_styles_[toLowerAscii(sig.name)] = st;
    }
}

LexResult AvsLexer::lex(std::string_view src) const {
    LexResult out;
    const std::size_t n = src.size();
    out.styles.assign(n, static_cast<std::uint8_t>(AvsStyleId::Default));

    auto fill = [&](std::size_t from, std::size_t to, AvsStyleId st) {
        const auto b = static_cast<std::uint8_t>(st);
        const std::size_t end = std::min(to, n);
        for (std::size_t k = from; k < end; ++k) {
            out.styles[k] = b;
        }
    };

    int cur_fold = 0;
    int line_start_fold = 0;
    int nested_comment = 0;

    auto finish_line = [&](bool has_more) {
        int lvl = kFoldBase + std::max(0, line_start_fold);
        if (cur_fold > line_start_fold) {
            lvl |= kFoldHeaderFlag;
        }
        out.line_fold_levels.push_back(lvl);
        line_start_fold = std::max(0, cur_fold);
        (void)has_more;
    };

    std::size_t i = 0;
    while (i < n) {
        const char ch = src[i];

        if (ch == '\n') {
            finish_line(true);
            ++i;
            continue;
        }

        // Line comment '#'
        if (ch == '#') {
            const std::size_t start = i;
            while (i < n && src[i] != '\n') {
                ++i;
            }
            fill(start, i, AvsStyleId::Comment);
            continue;
        }

        // Block comment /* ... */
        if (ch == '/' && i + 1 < n && src[i + 1] == '*') {
            const std::size_t start = i;
            i += 2;
            while (i < n) {
                if (src[i] == '\n') {
                    fill(start, i + 1, AvsStyleId::Comment);
                    finish_line(true);
                    ++i;
                    continue;
                }
                if (src[i] == '*' && i + 1 < n && src[i + 1] == '/') {
                    i += 2;
                    break;
                }
                ++i;
            }
            fill(start, i, AvsStyleId::Comment);
            continue;
        }

        // Nested comment [* ... *]
        if (ch == '[' && i + 1 < n && src[i + 1] == '*') {
            const std::size_t start = i;
            nested_comment = 1;
            i += 2;
            while (i < n && nested_comment > 0) {
                if (src[i] == '\n') {
                    fill(start, i + 1, AvsStyleId::Comment);
                    finish_line(true);
                    ++i;
                    continue;
                }
                if (src[i] == '[' && i + 1 < n && src[i + 1] == '*') {
                    ++nested_comment;
                    i += 2;
                } else if (src[i] == '*' && i + 1 < n && src[i + 1] == ']') {
                    --nested_comment;
                    i += 2;
                } else {
                    ++i;
                }
            }
            fill(start, i, AvsStyleId::Comment);
            continue;
        }

        // AvsPmod user slider / toggle tag [< ... >]
        if (ch == '[' && i + 1 < n && src[i + 1] == '<') {
            const std::size_t start = i;
            const bool is_closing_tag = (i + 2 < n && src[i + 2] == '/');
            i += 2;
            bool is_slider = false;
            bool is_sep = false;
            while (i < n && !(src[i] == '>' && i + 1 < n && src[i + 1] == ']')) {
                if (src[i] == '"') {
                    is_slider = true;
                }
                if (src[i] == '\n') {
                    break;
                }
                ++i;
            }
            if (i + 1 < n && src[i] == '>' && src[i + 1] == ']') {
                const std::string_view tag_body = src.substr(start + 2, i - (start + 2));
                is_sep = toLowerAscii(tag_body).starts_with("separator");
                i += 2;
            }
            fill(start, i, AvsStyleId::SliderTag);
            if (!is_slider && !is_sep) {
                if (is_closing_tag) {
                    cur_fold = std::max(0, cur_fold - 1);
                } else {
                    ++cur_fold;
                }
            }
            continue;
        }

        // Strings: """...""", e"...", "..."
        if (ch == '"' || ((ch == 'e' || ch == 'E') && i + 1 < n && src[i + 1] == '"')) {
            const std::size_t start = i;
            const bool escaped = (ch == 'e' || ch == 'E');
            if (escaped) {
                ++i;
            }
            if (!escaped && i + 2 < n && src[i + 1] == '"' && src[i + 2] == '"') {
                i += 3;
                while (i < n) {
                    if (src[i] == '\n') {
                        fill(start, i + 1, AvsStyleId::String);
                        finish_line(true);
                        ++i;
                        continue;
                    }
                    if (src[i] == '"' && i + 2 < n && src[i + 1] == '"' && src[i + 2] == '"') {
                        i += 3;
                        break;
                    }
                    ++i;
                }
            } else {
                ++i;
                while (i < n && src[i] != '\n') {
                    if (escaped && src[i] == '\\' && i + 1 < n) {
                        i += 2;
                        continue;
                    }
                    if (src[i] == '"') {
                        ++i;
                        break;
                    }
                    ++i;
                }
            }
            fill(start, i, AvsStyleId::String);
            continue;
        }

        // Hex color literal $RRGGBB or numeric literal
        if (ch == '$' && i + 1 < n && std::isxdigit(static_cast<unsigned char>(src[i + 1]))) {
            const std::size_t start = i++;
            while (i < n && std::isxdigit(static_cast<unsigned char>(src[i]))) {
                ++i;
            }
            fill(start, i, AvsStyleId::Number);
            continue;
        }
        if (std::isdigit(static_cast<unsigned char>(ch))) {
            const std::size_t start = i++;
            while (i < n && (std::isalnum(static_cast<unsigned char>(src[i])) || src[i] == '.')) {
                ++i;
            }
            fill(start, i, AvsStyleId::Number);
            continue;
        }

        // Identifiers, keywords, internal/plugin/script functions
        if (isIdentStart(ch)) {
            const std::size_t start = i++;
            while (i < n && isIdentChar(src[i])) {
                ++i;
            }
            const std::string low = toLowerAscii(src.substr(start, i - start));
            if (isKeyword(low)) {
                fill(start, i, AvsStyleId::Keyword);
            } else if (const auto it = symbol_styles_.find(low); it != symbol_styles_.end()) {
                fill(start, i, it->second);
            } else {
                fill(start, i, AvsStyleId::Identifier);
            }
            continue;
        }

        // Braces (code folding) & operators
        if (ch == '{') {
            ++cur_fold;
            fill(i, i + 1, AvsStyleId::Operator);
            ++i;
            continue;
        }
        if (ch == '}') {
            cur_fold = std::max(0, cur_fold - 1);
            fill(i, i + 1, AvsStyleId::Operator);
            ++i;
            continue;
        }
        if (std::ispunct(static_cast<unsigned char>(ch))) {
            fill(i, i + 1, AvsStyleId::Operator);
        }
        ++i;
    }

    finish_line(false);
    return out;
}

}  // namespace avsprism::engine
