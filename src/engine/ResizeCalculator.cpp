#include "engine/ResizeCalculator.h"
#include "engine/AvsLexer.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <numeric>

namespace avsprism::engine {

namespace {

bool isIdentChar(unsigned char c) noexcept {
    return std::isalnum(c) != 0 || c == '_';
}

bool endsWithResizeAscii(std::string_view ident) noexcept {
    constexpr std::string_view kSuffix = "resize";
    if (ident.size() < kSuffix.size()) {
        return false;
    }
    const std::size_t off = ident.size() - kSuffix.size();
    for (std::size_t i = 0; i < kSuffix.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(ident[off + i])) != kSuffix[i]) {
            return false;
        }
    }
    return true;
}

std::string_view trimView(std::string_view sv) noexcept {
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.front())) != 0) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.back())) != 0) {
        sv.remove_suffix(1);
    }
    return sv;
}

bool parsePositiveInt(std::string_view s, int& out) noexcept {
    s = trimView(s);
    int v = 0;
    const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
    if (ec != std::errc{} || ptr != s.data() + s.size() || v <= 0) {
        return false;
    }
    out = v;
    return true;
}

}  // namespace

RationalPar RationalPar::reduced() const noexcept {
    if (num <= 0 || den <= 0) {
        return {1, 1};
    }
    const int g = std::gcd(num, den);
    return {num / g, den / g};
}

std::vector<ParPreset> standardParPresets() {
    return {
        {"Square pixels (1:1)", {1, 1}},
        {"ITU-R BT.601 NTSC 4:3 (10:11)", {10, 11}},
        {"ITU-R BT.601 NTSC 16:9 (40:33)", {40, 33}},
        {"ITU-R BT.601 PAL 4:3 (12:11)", {12, 11}},
        {"ITU-R BT.601 PAL 16:9 (16:11)", {16, 11}},
        {"Generic DVD NTSC 4:3 (8:9)", {8, 9}},
        {"Generic DVD NTSC 16:9 (32:27)", {32, 27}},
        {"Generic DVD PAL 4:3 (16:15)", {16, 15}},
        {"Generic DVD PAL 16:9 (64:45)", {64, 45}},
        {"HDV / Blu-ray 1440x1080 (4:3)", {4, 3}},
    };
}

std::vector<std::string> standardResizeTemplates() {
    return {
        "LanczosResize(%width%, %height%)",
        "Spline36Resize(%width%, %height%)",
        "Spline64Resize(%width%, %height%)",
        "BicubicResize(%width%, %height%)",
        "BilinearResize(%width%, %height%)",
        "BlackmanResize(%width%, %height%)",
        "SincResize(%width%, %height%)",
        "PointResize(%width%, %height%)",
        "z_Spline36Resize(%width%, %height%)",
    };
}

RationalPar computeParFromDar(int width, int height, int dar_num, int dar_den) noexcept {
    if (width <= 0 || height <= 0 || dar_num <= 0 || dar_den <= 0) {
        return {1, 1};
    }
    const std::int64_t n = static_cast<std::int64_t>(dar_num) * static_cast<std::int64_t>(height);
    const std::int64_t d = static_cast<std::int64_t>(dar_den) * static_cast<std::int64_t>(width);
    const std::int64_t g = std::gcd(n, d);
    return {static_cast<int>(n / g), static_cast<int>(d / g)};
}

std::optional<D2vAspectInfo> parseD2vAspectInfo(std::string_view d2v_text) {
    int width = 0;
    int height = 0;
    std::string aspect_raw;

    std::size_t pos = 0;
    while (pos < d2v_text.size()) {
        const std::size_t nl = d2v_text.find('\n', pos);
        std::string_view line =
            (nl == std::string_view::npos) ? d2v_text.substr(pos) : d2v_text.substr(pos, nl - pos);
        pos = (nl == std::string_view::npos) ? d2v_text.size() : nl + 1;
        line = trimView(line);
        const std::size_t eq = line.find('=');
        if (eq == std::string_view::npos) {
            continue;
        }
        const std::string_view key = trimView(line.substr(0, eq));
        const std::string_view val = trimView(line.substr(eq + 1));

        if (key == "Picture_Size") {
            const std::size_t sep = val.find_first_of("xX");
            if (sep != std::string_view::npos) {
                (void)parsePositiveInt(val.substr(0, sep), width);
                (void)parsePositiveInt(val.substr(sep + 1), height);
            }
        } else if (key == "Aspect_Ratio") {
            aspect_raw = std::string(val);
        }
    }

    if (width <= 0 || height <= 0 || aspect_raw.empty()) {
        return std::nullopt;
    }

    D2vAspectInfo info;
    info.width = width;
    info.height = height;
    info.aspect_label = aspect_raw;

    const std::size_t colon = aspect_raw.find(':');
    if (colon != std::string::npos) {
        int dar_n = 0;
        int dar_d = 0;
        const std::string_view lhs = trimView(std::string_view(aspect_raw).substr(0, colon));
        const std::string_view rhs = trimView(std::string_view(aspect_raw).substr(colon + 1));
        if (parsePositiveInt(lhs, dar_n) && parsePositiveInt(rhs, dar_d)) {
            info.par = computeParFromDar(width, height, dar_n, dar_d);
            return info;
        }
        try {
            const double d_n = std::stod(std::string(lhs));
            const double d_d = std::stod(std::string(rhs));
            if (d_n > 0.0 && d_d > 0.0) {
                info.par = computeParFromDar(width, height, static_cast<int>(std::llround(d_n * 100.0)),
                                             static_cast<int>(std::llround(d_d * 100.0)));
                return info;
            }
        } catch (...) {
        }
    }
    return std::nullopt;
}

std::vector<ResizeCandidate> generateResizeCandidates(const ResizeCalcInput& input,
                                                      const ResizeCalcConfig& config) {
    std::vector<ResizeCandidate> out;
    if (input.width <= 0 || input.height <= 0) {
        return out;
    }

    const double in_par = input.par.value();
    const double tgt_par = config.targetPar().value();
    const double src_dar = (static_cast<double>(input.width) * in_par) /
                           static_cast<double>(input.height);
    if (src_dar <= 0.0 || tgt_par <= 0.0) {
        return out;
    }

    const int mod_w = std::clamp(config.block_w, 1, 256);
    const int mod_h = std::clamp(config.block_h, 1, 256);
    const int min_pct = std::clamp(config.min_percent, 1, 1000);
    const int max_pct = std::clamp(std::max(min_pct, config.max_percent), min_pct, 1000);
    const double max_err = std::max(0.0, config.max_ar_error_pct);

    const double base_w = static_cast<double>(input.width) * (in_par / tgt_par);
    const int raw_min_w = std::max(mod_w, static_cast<int>(std::floor(base_w * min_pct / 100.0)));
    const int raw_max_w = std::max(raw_min_w, static_cast<int>(std::ceil(base_w * max_pct / 100.0)));
    const int start_w = std::max(mod_w, ((raw_min_w + mod_w - 1) / mod_w) * mod_w);
    const int end_w = std::max(start_w, (raw_max_w / mod_w) * mod_w);

    const int count = (end_w - start_w) / mod_w + 1;
    out.reserve(static_cast<std::size_t>(std::min(count, 4096)));

    for (int w = start_w; w <= end_w; w += mod_w) {
        const double ideal_h = (static_cast<double>(w) * tgt_par) / src_dar;
        const int h = std::max(mod_h, static_cast<int>(std::llround(ideal_h / mod_h)) * mod_h);
        const double out_dar = (static_cast<double>(w) * tgt_par) / static_cast<double>(h);
        const double signed_err = ((out_dar - src_dar) / src_dar) * 100.0;
        const double abs_err = std::abs(signed_err);

        out.push_back(ResizeCandidate{
            .width = w,
            .height = h,
            .scale_percent = (static_cast<double>(w) / std::max(1.0, base_w)) * 100.0,
            .ar_error_pct = abs_err,
            .signed_ar_error_pct = signed_err,
            .pixel_count = static_cast<std::int64_t>(w) * static_cast<std::int64_t>(h),
            .within_error_limit = (abs_err <= max_err + 1e-9),
        });
    }
    return out;
}

int findDefaultResizeCandidateIndex(const std::vector<ResizeCandidate>& candidates,
                                    int target_width) noexcept {
    if (candidates.empty()) {
        return -1;
    }
    int best_idx = 0;
    double best_dist = 1e18;
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        const double dist = (target_width > 0)
                                ? std::abs(static_cast<double>(candidates[i].width - target_width))
                                : std::abs(candidates[i].scale_percent - 100.0);
        if (dist < best_dist) {
            best_dist = dist;
            best_idx = static_cast<int>(i);
        }
    }
    return best_idx;
}

std::optional<int> findPrevLowErrorCandidate(const std::vector<ResizeCandidate>& candidates,
                                             int current_index, double max_ar_error_pct) noexcept {
    const int n = static_cast<int>(candidates.size());
    const int start = std::min(current_index - 1, n - 1);
    for (int i = start; i >= 0; --i) {
        if (candidates[static_cast<std::size_t>(i)].ar_error_pct <= max_ar_error_pct + 1e-9) {
            return i;
        }
    }
    return std::nullopt;
}

std::optional<int> findNextLowErrorCandidate(const std::vector<ResizeCandidate>& candidates,
                                             int current_index, double max_ar_error_pct) noexcept {
    const int n = static_cast<int>(candidates.size());
    const int start = std::max(0, current_index + 1);
    for (int i = start; i < n; ++i) {
        if (candidates[static_cast<std::size_t>(i)].ar_error_pct <= max_ar_error_pct + 1e-9) {
            return i;
        }
    }
    return std::nullopt;
}

std::string formatResizeCommand(std::string_view resize_template, int width, int height) {
    std::string tpl =
        resize_template.empty() ? "LanczosResize(%width%, %height%)" : std::string(resize_template);
    const std::string w_str = std::to_string(std::max(1, width));
    const std::string h_str = std::to_string(std::max(1, height));

    auto replaceAll = [](std::string& str, std::string_view from, std::string_view to) {
        std::size_t pos = 0;
        while ((pos = str.find(from, pos)) != std::string::npos) {
            str.replace(pos, from.size(), to);
            pos += to.size();
        }
    };
    replaceAll(tpl, "%width%", w_str);
    replaceAll(tpl, "%height%", h_str);
    return tpl;
}

std::optional<std::pair<std::size_t, std::size_t>> findLastResizeCallSpan(std::string_view script) {
    if (script.size() < 8) {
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
    while (i < script.size()) {
        if (!isCode(i) || !isIdentChar(static_cast<unsigned char>(script[i]))) {
            ++i;
            continue;
        }
        const std::size_t start = i;
        while (i < script.size() && isCode(i) && isIdentChar(static_cast<unsigned char>(script[i]))) {
            ++i;
        }
        const std::string_view ident = script.substr(start, i - start);
        if (!endsWithResizeAscii(ident)) {
            continue;
        }
        std::size_t j = i;
        while (j < script.size() &&
               (script[j] == ' ' || script[j] == '\t' || script[j] == '\r' || script[j] == '\n')) {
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
                            last_span = std::make_pair(start, k + 1);
                            i = k + 1;
                            break;
                        }
                    }
                }
                ++k;
            }
        }
    }
    return last_span;
}

ResizeScriptEdit applyResizeCommandToScript(std::string_view script, std::size_t cursor_byte_offset,
                                            std::string_view resize_command, CropInsertMode mode) {
    ResizeScriptEdit edit;
    edit.resize_statement = std::string(resize_command);
    const std::string_view eol = (script.find("\r\n") != std::string_view::npos) ? "\r\n" : "\n";

    if (mode == CropInsertMode::CopyToClipboard) {
        edit.updated_script = std::string(script);
        edit.new_cursor_offset = std::min(cursor_byte_offset, script.size());
        edit.script_modified = false;
        return edit;
    }

    if (mode == CropInsertMode::ReplaceExistingOrEnd) {
        if (const auto span = findLastResizeCallSpan(script); span.has_value()) {
            edit.updated_script.reserve(script.size() + edit.resize_statement.size());
            edit.updated_script.append(script.substr(0, span->first));
            edit.updated_script.append(edit.resize_statement);
            edit.updated_script.append(script.substr(span->second));
            edit.new_cursor_offset = span->first + edit.resize_statement.size();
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
        edit.updated_script.append(edit.resize_statement);
        edit.updated_script.append(eol);
        edit.new_cursor_offset = edit.updated_script.size();
        edit.script_modified = true;
        return edit;
    }

    const std::size_t pos = std::min(cursor_byte_offset, script.size());
    std::string insertion;
    if (pos > 0 && script[pos - 1] != '\n') {
        insertion.append(eol);
    }
    insertion.append(edit.resize_statement);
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
