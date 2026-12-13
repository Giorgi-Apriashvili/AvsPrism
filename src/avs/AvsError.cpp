#include "avs/AvsError.h"

#include <charconv>

namespace avsprism::avs {

namespace {

std::string_view trimView(std::string_view s) noexcept {
    while (!s.empty() &&
           (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' || s.front() == '\n')) {
        s.remove_prefix(1);
    }
    while (!s.empty() &&
           (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n')) {
        s.remove_suffix(1);
    }
    return s;
}

bool parsePositiveInt(std::string_view s, int& out) noexcept {
    s = trimView(s);
    int v = 0;
    const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
    if (ec != std::errc{} || v <= 0) {
        return false;
    }
    out = v;
    return true;
}

}  // namespace

ScriptError parseAvsError(std::string_view raw_error) {
    ScriptError err;
    err.raw_message = std::string(raw_error);
    err.message = std::string(trimView(raw_error));

    const auto close_paren = raw_error.rfind(')');
    if (close_paren == std::string_view::npos) {
        return err;
    }
    const auto open_paren = raw_error.rfind('(', close_paren);
    if (open_paren == std::string_view::npos || open_paren >= close_paren) {
        return err;
    }

    const std::string_view loc = raw_error.substr(open_paren + 1, close_paren - open_paren - 1);
    const auto line_tag = loc.rfind(", line ");
    if (line_tag == std::string_view::npos) {
        return err;
    }

    err.file = std::string(trimView(loc.substr(0, line_tag)));
    const std::string_view after_line = loc.substr(line_tag + 7);
    const auto col_tag = after_line.find(", column ");
    if (col_tag != std::string_view::npos) {
        (void)parsePositiveInt(after_line.substr(0, col_tag), err.line);
        (void)parsePositiveInt(after_line.substr(col_tag + 9), err.column);
    } else {
        (void)parsePositiveInt(after_line, err.line);
    }

    const std::string_view head = trimView(raw_error.substr(0, open_paren));
    if (!head.empty()) {
        err.message = std::string(head);
    }
    return err;
}

}  // namespace avsprism::avs
