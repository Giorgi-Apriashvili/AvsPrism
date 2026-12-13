#include "engine/SliderParser.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace avsprism::engine {

namespace {

std::string_view trimView(std::string_view sv) noexcept {
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.front())) != 0) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.back())) != 0) {
        sv.remove_suffix(1);
    }
    return sv;
}

std::string toLowerAscii(std::string_view s) {
    std::string out(s);
    for (char& ch : out) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return out;
}

std::optional<double> parseNumber(std::string_view sv) noexcept {
    sv = trimView(sv);
    if (sv.empty()) {
        return std::nullopt;
    }
    double val = 0.0;
    const auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), val);
    if (ec != std::errc{} || ptr != sv.data() + sv.size() || !std::isfinite(val)) {
        return std::nullopt;
    }
    return val;
}

int countDecimals(std::string_view sv) noexcept {
    const auto dot = sv.find('.');
    if (dot == std::string_view::npos) {
        return 0;
    }
    int count = 0;
    for (std::size_t i = dot + 1; i < sv.size(); ++i) {
        if (std::isdigit(static_cast<unsigned char>(sv[i])) != 0) {
            ++count;
        } else {
            break;
        }
    }
    return count;
}

bool parseNumericSliderTag(std::string_view script, std::size_t tag_start, std::size_t tag_end,
                           const std::string& active_group, SliderDef& out) {
    // Inner content between "[<" and ">]"
    const std::size_t inner_start = tag_start + 2;
    const std::size_t inner_end = tag_end - 2;
    if (inner_end <= inner_start) {
        return false;
    }
    const std::string_view inner = script.substr(inner_start, inner_end - inner_start);

    // Must begin with a quoted label: "Label", min, max, val [% step] [+|-]
    std::size_t pos = 0;
    while (pos < inner.size() && std::isspace(static_cast<unsigned char>(inner[pos])) != 0) {
        ++pos;
    }
    if (pos >= inner.size() || inner[pos] != '"') {
        return false;
    }
    const std::size_t q_close = inner.find('"', pos + 1);
    if (q_close == std::string_view::npos) {
        return false;
    }
    out.label = std::string(inner.substr(pos + 1, q_close - pos - 1));
    out.group = active_group;

    // Split remaining tokens by ','
    pos = q_close + 1;
    std::vector<std::pair<std::size_t, std::size_t>> parts;
    while (pos < inner.size()) {
        if (inner[pos] == ',') {
            ++pos;
        }
        const std::size_t start = pos;
        const std::size_t comma = inner.find(',', pos);
        const std::size_t end = (comma == std::string_view::npos) ? inner.size() : comma;
        parts.emplace_back(start, end);
        pos = end;
    }
    if (parts.size() < 3) {
        return false;
    }

    const std::string_view min_sv = trimView(inner.substr(parts[0].first, parts[0].second - parts[0].first));
    const std::string_view max_sv = trimView(inner.substr(parts[1].first, parts[1].second - parts[1].first));
    const auto min_val = parseNumber(min_sv);
    const auto max_val = parseNumber(max_sv);
    if (!min_val.has_value() || !max_val.has_value()) {
        return false;
    }

    // Parse 3rd token: value [% step] [+|-]
    std::size_t val_rel_start = parts[2].first;
    std::size_t val_rel_end = parts[2].second;
    while (val_rel_start < val_rel_end &&
           std::isspace(static_cast<unsigned char>(inner[val_rel_start])) != 0) {
        ++val_rel_start;
    }
    while (val_rel_end > val_rel_start &&
           std::isspace(static_cast<unsigned char>(inner[val_rel_end - 1])) != 0) {
        --val_rel_end;
    }
    if (val_rel_end <= val_rel_start) {
        return false;
    }

    out.rescale_mode = '\0';
    if (inner[val_rel_end - 1] == '+' || inner[val_rel_end - 1] == '-') {
        // Ensure it's a suffix, not the only sign
        if (val_rel_end - val_rel_start > 1) {
            out.rescale_mode = inner[val_rel_end - 1];
            --val_rel_end;
            while (val_rel_end > val_rel_start &&
                   std::isspace(static_cast<unsigned char>(inner[val_rel_end - 1])) != 0) {
                --val_rel_end;
            }
        }
    }

    std::size_t num_end = val_rel_end;
    out.step = 0.0;
    std::string_view step_sv;
    const std::string_view val_clause = inner.substr(val_rel_start, val_rel_end - val_rel_start);
    if (const auto pct = val_clause.find('%'); pct != std::string_view::npos) {
        num_end = val_rel_start + pct;
        while (num_end > val_rel_start &&
               std::isspace(static_cast<unsigned char>(inner[num_end - 1])) != 0) {
            --num_end;
        }
        step_sv = trimView(val_clause.substr(pct + 1));
        if (const auto st = parseNumber(step_sv); st.has_value() && *st > 0.0) {
            out.step = *st;
        }
    }

    const std::string_view cur_sv = inner.substr(val_rel_start, num_end - val_rel_start);
    const auto cur_val = parseNumber(cur_sv);
    if (!cur_val.has_value()) {
        return false;
    }

    out.min_value = *min_val;
    out.max_value = *max_val;
    out.current_value = *cur_val;
    out.decimals = std::max({countDecimals(min_sv), countDecimals(max_sv), countDecimals(cur_sv),
                             countDecimals(step_sv)});
    out.is_float = (out.decimals > 0) || (min_sv.find('.') != std::string_view::npos) ||
                   (max_sv.find('.') != std::string_view::npos) ||
                   (cur_sv.find('.') != std::string_view::npos);
    if (out.is_float) {
        out.decimals = std::clamp(out.decimals, 1, 4);
    }

    out.tag_start = tag_start;
    out.tag_end = tag_end;
    out.value_start = inner_start + val_rel_start;
    out.value_end = inner_start + num_end;
    return true;
}

}  // namespace

ParsedSliders SliderParser::parse(std::string_view script_utf8) {
    ParsedSliders result;
    if (script_utf8.find("[<") == std::string_view::npos) {
        return result;
    }

    std::string active_group;
    bool in_string = false;
    bool in_comment = false;

    for (std::size_t i = 0; i < script_utf8.size();) {
        const char ch = script_utf8[i];
        if (in_comment) {
            if (ch == '\n') {
                in_comment = false;
            }
            ++i;
            continue;
        }
        if (in_string) {
            if (ch == '"') {
                in_string = false;
            }
            ++i;
            continue;
        }
        if (ch == '#') {
            in_comment = true;
            ++i;
            continue;
        }
        if (ch == '"') {
            in_string = true;
            ++i;
            continue;
        }
        if (ch == '[' && i + 1 < script_utf8.size() && script_utf8[i + 1] == '<') {
            const std::size_t close = script_utf8.find(">]", i + 2);
            if (close == std::string_view::npos) {
                break;
            }
            const std::size_t tag_start = i;
            const std::size_t tag_end = close + 2;
            const std::string_view inner = trimView(script_utf8.substr(i + 2, close - (i + 2)));

            // 1. Numeric slider: [<"Label", min, max, val>]
            SliderDef slider;
            if (parseNumericSliderTag(script_utf8, tag_start, tag_end, active_group, slider)) {
                result.sliders.push_back(std::move(slider));
                i = tag_end;
                continue;
            }

            // 2. Separator: [<separator>] or [<separator="Title">]
            const std::string low_inner = toLowerAscii(inner);
            if (low_inner.starts_with("separator")) {
                SeparatorDef sep;
                sep.tag_start = tag_start;
                sep.tag_end = tag_end;
                if (const auto q1 = inner.find('"'); q1 != std::string_view::npos) {
                    if (const auto q2 = inner.find('"', q1 + 1); q2 != std::string_view::npos) {
                        sep.title = std::string(inner.substr(q1 + 1, q2 - q1 - 1));
                    }
                }
                active_group = sep.title;
                result.separators.push_back(std::move(sep));
                i = tag_end;
                continue;
            }

            // 3. Toggle / Radio block: [<Name=1>] ... [</Name>] or [<Group/Opt=1>] ... [</Group>]
            if (!inner.empty() && inner.front() != '/') {
                std::string_view name_sv = inner;
                bool enabled = true;
                bool has_flag = false;
                std::size_t flag_offset = close;

                if (const auto eq = inner.rfind('='); eq != std::string_view::npos) {
                    const std::string_view rhs = trimView(inner.substr(eq + 1));
                    if (rhs == "0" || rhs == "1") {
                        enabled = (rhs == "1");
                        has_flag = true;
                        const std::size_t raw_eq = script_utf8.find('=', tag_start + 2);
                        if (raw_eq != std::string_view::npos && raw_eq < close) {
                            flag_offset = script_utf8.find_first_of("01", raw_eq + 1);
                        }
                        name_sv = trimView(inner.substr(0, eq));
                    }
                }

                std::string close_key(name_sv);
                std::string radio_group;
                std::string option_label(name_sv);
                if (const auto slash = name_sv.find('/'); slash != std::string_view::npos) {
                    radio_group = std::string(trimView(name_sv.substr(0, slash)));
                    option_label = std::string(trimView(name_sv.substr(slash + 1)));
                    close_key = radio_group;
                }

                const std::string expected_close = "[</" + close_key + ">]";
                const std::string expected_full_close = "[</" + std::string(name_sv) + ">]";
                std::size_t cpos = script_utf8.find(expected_close, tag_end);
                std::size_t clen = expected_close.size();
                if (cpos == std::string_view::npos && expected_full_close != expected_close) {
                    cpos = script_utf8.find(expected_full_close, tag_end);
                    clen = expected_full_close.size();
                }

                if (cpos != std::string_view::npos) {
                    ToggleDef tog;
                    tog.name = std::string(name_sv);
                    tog.group = active_group;
                    tog.radio_group = std::move(radio_group);
                    tog.option_label = std::move(option_label);
                    tog.enabled = enabled;
                    tog.open_start = tag_start;
                    tog.open_end = tag_end;
                    tog.body_start = tag_end;
                    tog.body_end = cpos;
                    tog.close_start = cpos;
                    tog.close_end = cpos + clen;
                    tog.flag_start = flag_offset;
                    tog.has_explicit_flag = has_flag;
                    result.toggles.push_back(std::move(tog));
                }
            }
            i = tag_end;
            continue;
        }
        ++i;
    }

    return result;
}

std::string SliderParser::preprocessForAviSynth(std::string_view script_utf8) {
    if (script_utf8.find("[<") == std::string_view::npos) {
        return std::string(script_utf8);
    }

    const ParsedSliders parsed = parse(script_utf8);
    std::string out(script_utf8);

    auto blankPreserveNewlines = [&](std::size_t start, std::size_t end) {
        const std::size_t clamped_end = std::min(end, out.size());
        for (std::size_t p = start; p < clamped_end; ++p) {
            if (out[p] != '\n' && out[p] != '\r') {
                out[p] = ' ';
            }
        }
    };

    // 1. Blank separator tags
    for (const auto& sep : parsed.separators) {
        blankPreserveNewlines(sep.tag_start, sep.tag_end);
    }

    // 2. Replace numeric slider tags with their exact numeric value + padding (preserves offsets!)
    for (const auto& s : parsed.sliders) {
        if (s.value_end <= out.size() && s.tag_end <= out.size()) {
            const std::string val_text = out.substr(s.value_start, s.value_end - s.value_start);
            blankPreserveNewlines(s.tag_start, s.tag_end);
            std::copy(val_text.begin(), val_text.end(), out.begin() + static_cast<std::ptrdiff_t>(s.tag_start));
        }
    }

    // 3. Process toggles (open/close tags blanked; disabled toggle bodies blanked preserving newlines!)
    for (const auto& tog : parsed.toggles) {
        blankPreserveNewlines(tog.open_start, tog.open_end);
        blankPreserveNewlines(tog.close_start, tog.close_end);
        if (!tog.enabled) {
            blankPreserveNewlines(tog.body_start, tog.body_end);
        }
    }

    return out;
}

std::string SliderParser::formatSliderValue(const SliderDef& def, double value) {
    double clamped = std::clamp(value, std::min(def.min_value, def.max_value),
                                std::max(def.min_value, def.max_value));
    if (def.step > 0.0) {
        clamped = def.min_value + std::round((clamped - def.min_value) / def.step) * def.step;
        clamped = std::clamp(clamped, std::min(def.min_value, def.max_value),
                             std::max(def.min_value, def.max_value));
    }
    if (!def.is_float) {
        return std::to_string(static_cast<long long>(std::llround(clamped)));
    }
    char buf[64]{};
    std::snprintf(buf, sizeof(buf), "%.*f", std::clamp(def.decimals, 1, 4), clamped);
    return std::string(buf);
}

std::string SliderParser::updateSliderValue(std::string_view script_utf8, std::size_t slider_index,
                                            double new_value) {
    const ParsedSliders parsed = parse(script_utf8);
    if (slider_index >= parsed.sliders.size()) {
        return std::string(script_utf8);
    }
    const auto& s = parsed.sliders[slider_index];
    const std::string formatted = formatSliderValue(s, new_value);
    std::string out;
    out.reserve(script_utf8.size() + 16);
    out.append(script_utf8.substr(0, s.value_start));
    out.append(formatted);
    out.append(script_utf8.substr(s.value_end));
    return out;
}

std::string SliderParser::setToggleEnabled(std::string_view script_utf8, std::size_t toggle_index,
                                           bool enabled) {
    const ParsedSliders parsed = parse(script_utf8);
    if (toggle_index >= parsed.toggles.size()) {
        return std::string(script_utf8);
    }
    const auto& target = parsed.toggles[toggle_index];

    struct Edit {
        std::size_t start = 0;
        std::size_t end = 0;
        std::string replacement;
    };
    std::vector<Edit> edits;

    auto pushFlagEdit = [&](const ToggleDef& tog, bool state) {
        const std::string digit = state ? "1" : "0";
        if (tog.has_explicit_flag && tog.flag_start < script_utf8.size()) {
            edits.push_back({tog.flag_start, tog.flag_start + 1, digit});
        } else {
            edits.push_back({tog.open_end - 2, tog.open_end - 2, "=" + digit});
        }
    };

    pushFlagEdit(target, enabled);
    if (enabled && !target.radio_group.empty()) {
        for (std::size_t i = 0; i < parsed.toggles.size(); ++i) {
            if (i != toggle_index && parsed.toggles[i].radio_group == target.radio_group) {
                pushFlagEdit(parsed.toggles[i], false);
            }
        }
    }

    std::sort(edits.begin(), edits.end(),
              [](const Edit& a, const Edit& b) { return a.start > b.start; });

    std::string out(script_utf8);
    for (const auto& e : edits) {
        out.replace(e.start, e.end - e.start, e.replacement);
    }
    return out;
}

std::string SliderParser::generateSliderCall(const avs::FunctionSignature& sig,
                                             const FunctionDoc* doc) {
    std::ostringstream os;
    os << sig.name << "(";
    bool first = true;
    for (std::size_t i = 0; i < sig.params.size(); ++i) {
        const auto& p = sig.params[i];
        if (i == 0 && p.type == avs::ParamType::Clip) {
            continue;  // Implicit last clip
        }
        if (p.type != avs::ParamType::Int && p.type != avs::ParamType::Float) {
            continue;
        }
        if (p.name.empty()) {
            continue;
        }
        if (!first) {
            os << ", ";
        }
        first = false;

        double mn = (p.type == avs::ParamType::Float) ? 0.0 : 0.0;
        double mx = (p.type == avs::ParamType::Float) ? 2.0 : 100.0;
        double def_v = (p.type == avs::ParamType::Float) ? 1.0 : 0.0;
        if (doc != nullptr) {
            for (const auto& pd : doc->params) {
                if (toLowerAscii(pd.name) == toLowerAscii(p.name)) {
                    if (pd.min_value.has_value()) {
                        mn = *pd.min_value;
                    }
                    if (pd.max_value.has_value()) {
                        mx = *pd.max_value;
                    }
                    if (const auto parsed_def = parseNumber(pd.default_value)) {
                        def_v = *parsed_def;
                    }
                    break;
                }
            }
        }

        os << p.name << "=[<\"" << sig.name << " " << p.name << "\", ";
        if (p.type == avs::ParamType::Float) {
            char b[96]{};
            std::snprintf(b, sizeof(b), "%.2f, %.2f, %.2f", mn, mx, std::clamp(def_v, mn, mx));
            os << b;
        } else {
            os << static_cast<long long>(std::llround(mn)) << ", "
               << static_cast<long long>(std::llround(mx)) << ", "
               << static_cast<long long>(std::llround(std::clamp(def_v, mn, mx)));
        }
        os << ">]";
    }
    os << ")";
    return os.str();
}

}  // namespace avsprism::engine
