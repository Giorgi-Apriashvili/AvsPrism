#include "engine/CropAnalyzer.h"
#include "engine/AvsLexer.h"

#include <algorithm>
#include <cctype>

namespace avsprism::engine {

namespace {

bool isIdentChar(unsigned char c) noexcept {
    return std::isalnum(c) != 0 || c == '_';
}

bool iequalsAscii(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

}  // namespace

std::string formatCropCall(const CropMargins& margins) {
    const int r = (margins.right > 0) ? -margins.right : 0;
    const int b = (margins.bottom > 0) ? -margins.bottom : 0;
    return "Crop(" + std::to_string(margins.left) + ", " + std::to_string(margins.top) + ", " +
           std::to_string(r) + ", " + std::to_string(b) + ")";
}

std::optional<std::pair<std::size_t, std::size_t>> findLastCropCallSpan(std::string_view script) {
    if (script.size() < 6) {
        return std::nullopt;
    }
    AvsLexer lexer;
    const auto lexed = lexer.lex(script);
    if (lexed.styles.size() != script.size()) {
        return std::nullopt;
    }

    auto isCode = [&](std::size_t idx) noexcept {
        const auto st = static_cast<AvsStyleId>(lexed.styles[idx]);
        return st != AvsStyleId::Comment && st != AvsStyleId::String;
    };

    std::optional<std::pair<std::size_t, std::size_t>> last_span;
    std::size_t i = 0;
    while (i + 4 <= script.size()) {
        if (!isCode(i)) {
            ++i;
            continue;
        }
        if (iequalsAscii(script.substr(i, 4), "crop")) {
            const bool prev_ok =
                (i == 0) || !isIdentChar(static_cast<unsigned char>(script[i - 1]));
            const bool next_ok =
                (i + 4 >= script.size()) || !isIdentChar(static_cast<unsigned char>(script[i + 4]));
            if (prev_ok && next_ok) {
                std::size_t j = i + 4;
                while (j < script.size() &&
                       (script[j] == ' ' || script[j] == '\t' || script[j] == '\r' ||
                        script[j] == '\n')) {
                    ++j;
                }
                if (j < script.size() && script[j] == '(' && isCode(j)) {
                    int depth = 0;
                    std::size_t k = j;
                    while (k < script.size()) {
                        if (isCode(k)) {
                            if (script[k] == '(') {
                                ++depth;
                            } else if (script[k] == ')') {
                                --depth;
                                if (depth == 0) {
                                    last_span = std::make_pair(i, k + 1);
                                    i = k + 1;
                                    break;
                                }
                            }
                        }
                        ++k;
                    }
                    if (depth == 0) {
                        continue;
                    }
                }
            }
        }
        ++i;
    }
    return last_span;
}

CropScriptEdit applyCropCommandToScript(std::string_view script, std::size_t cursor_byte_offset,
                                        const CropMargins& margins, CropInsertMode mode) {
    CropScriptEdit edit;
    edit.crop_statement = formatCropCall(margins);
    const std::string_view eol = (script.find("\r\n") != std::string_view::npos) ? "\r\n" : "\n";

    if (mode == CropInsertMode::CopyToClipboard) {
        edit.updated_script = std::string(script);
        edit.new_cursor_offset = std::min(cursor_byte_offset, script.size());
        edit.script_modified = false;
        return edit;
    }

    if (mode == CropInsertMode::ReplaceExistingOrEnd) {
        if (const auto span = findLastCropCallSpan(script); span.has_value()) {
            edit.updated_script.reserve(script.size() + edit.crop_statement.size());
            edit.updated_script.append(script.substr(0, span->first));
            edit.updated_script.append(edit.crop_statement);
            edit.updated_script.append(script.substr(span->second));
            edit.new_cursor_offset = span->first + edit.crop_statement.size();
            edit.script_modified = true;
            edit.replaced_existing = true;
            return edit;
        }
        mode = CropInsertMode::AtScriptEnd;
    }

    if (mode == CropInsertMode::AtScriptEnd) {
        edit.updated_script = std::string(script);
        if (!edit.updated_script.empty() && edit.updated_script.back() != '\n') {
            edit.updated_script.append(eol);
        }
        edit.updated_script.append(edit.crop_statement);
        edit.updated_script.append(eol);
        edit.new_cursor_offset = edit.updated_script.size();
        edit.script_modified = true;
        return edit;
    }

    // AtCursor
    const std::size_t pos = std::min(cursor_byte_offset, script.size());
    std::string insertion;
    if (pos > 0 && script[pos - 1] != '\n') {
        insertion.append(eol);
    }
    insertion.append(edit.crop_statement);
    if (pos >= script.size() || (script[pos] != '\r' && script[pos] != '\n')) {
        insertion.append(eol);
    }

    edit.updated_script.reserve(script.size() + insertion.size());
    edit.updated_script.append(script.substr(0, pos));
    edit.updated_script.append(insertion);
    edit.updated_script.append(script.substr(pos));
    edit.new_cursor_offset = pos + insertion.size();
    edit.script_modified = true;
    return edit;
}

}  // namespace avsprism::engine
