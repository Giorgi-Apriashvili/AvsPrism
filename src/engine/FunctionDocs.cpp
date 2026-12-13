#include "engine/FunctionDocs.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <fstream>
#include <sstream>

namespace avsprism::engine {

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

std::optional<double> parseDouble(std::string_view s) noexcept {
    s = trimAscii(s);
    if (s.empty()) {
        return std::nullopt;
    }
    double val = 0.0;
    const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), val);
    if (ec != std::errc{}) {
        return std::nullopt;
    }
    return val;
}

ParamDoc parseAvsPmodParam(std::string_view spec) {
    ParamDoc out;
    spec = trimAscii(spec);

    // Optional range "(min to max)" at end
    if (const auto open_p = spec.rfind('(');
        open_p != std::string_view::npos && spec.ends_with(')')) {
        const std::string_view range = spec.substr(open_p + 1, spec.size() - open_p - 2);
        const std::string range_low = toLowerAscii(range);
        if (const auto to_pos = range_low.find(" to "); to_pos != std::string::npos) {
            out.min_value = parseDouble(range.substr(0, to_pos));
            out.max_value = parseDouble(range.substr(to_pos + 4));
            spec = trimAscii(spec.substr(0, open_p));
        }
    }

    // Optional default "=value"
    if (const auto eq = spec.find('='); eq != std::string_view::npos) {
        out.default_value = std::string(trimAscii(spec.substr(eq + 1)));
        spec = trimAscii(spec.substr(0, eq));
    }

    // Extract parameter name (possibly quoted "name" or trailing identifier)
    if (const auto q1 = spec.find('"'); q1 != std::string_view::npos) {
        const auto q2 = spec.find('"', q1 + 1);
        if (q2 != std::string_view::npos && q2 > q1 + 1) {
            out.name = std::string(spec.substr(q1 + 1, q2 - q1 - 1));
            return out;
        }
    }

    if (const auto sp = spec.rfind(' '); sp != std::string_view::npos) {
        out.name = std::string(trimAscii(spec.substr(sp + 1)));
    } else {
        out.name = std::string(spec);
    }
    return out;
}

}  // namespace

void FunctionDocs::loadCoreDefaults() {
    upsert({
        .name = "Tweak",
        .summary = "Adjusts hue, saturation, brightness, and contrast of YUV clips.",
        .params = {
            {"hue", "0.0", -180.0, 180.0, "Hue rotation in degrees"},
            {"sat", "1.0", 0.0, 10.0, "Chroma saturation multiplier"},
            {"bright", "0.0", -255.0, 255.0, "Luma brightness offset"},
            {"cont", "1.0", 0.0, 10.0, "Luma contrast multiplier"},
            {"coring", "true", std::nullopt, std::nullopt, "Clamp output to TV range"},
        },
    });
    upsert({
        .name = "Blur",
        .summary = "Applies a fast 3x3 spatial blur kernel.",
        .params = {
            {"amount", "1.0", -1.0, 1.58, "Horizontal blur strength"},
            {"amountV", "1.0", -1.0, 1.58, "Vertical blur strength"},
        },
    });
    upsert({
        .name = "Sharpen",
        .summary = "Applies a 3x3 sharpening kernel (inverse of Blur).",
        .params = {
            {"amount", "0.5", -1.58, 1.0, "Horizontal sharpen strength"},
            {"amountV", "0.5", -1.58, 1.0, "Vertical sharpen strength"},
        },
    });
    upsert({
        .name = "BicubicResize",
        .summary = "Mitchell-Netravali two-parameter cubic resampler.",
        .params = {
            {"target_width", "1280", 16.0, 7680.0, "Output width in pixels"},
            {"target_height", "720", 16.0, 4320.0, "Output height in pixels"},
            {"b", "0.333", 0.0, 1.0, "Cubic blur parameter"},
            {"c", "0.333", 0.0, 1.0, "Cubic ringing parameter"},
        },
    });
    upsert({
        .name = "Spline36Resize",
        .summary = "High-precision 36-tap spline resizer balancing sharpness and ringing.",
        .params = {
            {"target_width", "1280", 16.0, 7680.0, "Output width in pixels"},
            {"target_height", "720", 16.0, 4320.0, "Output height in pixels"},
        },
    });
    upsert({
        .name = "Levels",
        .summary = "Adjusts black point, gamma, white point, and output range.",
        .params = {
            {"input_low", "0", 0.0, 255.0, "Input black level"},
            {"gamma", "1.0", 0.1, 10.0, "Midtone gamma exponent"},
            {"input_high", "255", 0.0, 255.0, "Input white level"},
            {"output_low", "0", 0.0, 255.0, "Output black level"},
            {"output_high", "255", 0.0, 255.0, "Output white level"},
        },
    });
    upsert({
        .name = "ConvertBits",
        .summary = "Converts clip sample bit depth (8, 10, 12, 14, 16, or 32-bit float).",
        .params = {
            {"bits", "10", 8.0, 32.0, "Target bit depth"},
            {"dither", "-1", -1.0, 1.0, "Dither mode (-1=none, 0=ordered, 1=Floyd-Steinberg)"},
        },
    });
    upsert({
        .name = "Prefetch",
        .summary = "Enables AviSynth+ multithreaded filter graph execution.",
        .params = {
            {"threads", "4", 1.0, 64.0, "Number of worker threads"},
            {"frames", "8", 1.0, 128.0, "Number of frames prefetched ahead"},
        },
    });
}

std::size_t FunctionDocs::importAvsPmodText(std::string_view text) {
    std::size_t imported = 0;
    std::size_t pos = 0;

    while (pos < text.size()) {
        std::size_t end = text.find('\n', pos);
        if (end == std::string_view::npos) {
            end = text.size();
        }
        const std::string_view line = trimAscii(text.substr(pos, end - pos));
        pos = (end < text.size()) ? (end + 1) : text.size();

        if (line.empty() || line.front() == '#' || line.front() == '[') {
            continue;
        }
        const auto open_p = line.find('(');
        const auto close_p = line.rfind(')');
        if (open_p == std::string_view::npos || close_p == std::string_view::npos ||
            close_p <= open_p) {
            continue;
        }

        const std::string_view fn_name = trimAscii(line.substr(0, open_p));
        if (fn_name.empty()) {
            continue;
        }

        FunctionDoc doc;
        doc.name = std::string(fn_name);
        const std::string_view body = line.substr(open_p + 1, close_p - open_p - 1);

        // Split top-level commas (respecting parentheses inside "(min to max)")
        int depth = 0;
        std::size_t start = 0;
        for (std::size_t i = 0; i <= body.size(); ++i) {
            if (i < body.size()) {
                if (body[i] == '(') ++depth;
                else if (body[i] == ')' && depth > 0) --depth;
            }
            if (i == body.size() || (body[i] == ',' && depth == 0)) {
                const auto slice = trimAscii(body.substr(start, i - start));
                if (!slice.empty()) {
                    doc.params.push_back(parseAvsPmodParam(slice));
                }
                start = i + 1;
            }
        }

        upsert(std::move(doc));
        ++imported;
    }

    return imported;
}

std::size_t FunctionDocs::importAvsPmodFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return 0;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    return importAvsPmodText(ss.str());
}

void FunctionDocs::upsert(FunctionDoc doc) {
    if (doc.name.empty()) {
        return;
    }
    docs_.insert_or_assign(toLowerAscii(doc.name), std::move(doc));
}

const FunctionDoc* FunctionDocs::find(std::string_view name) const noexcept {
    const auto it = docs_.find(toLowerAscii(name));
    return (it != docs_.end()) ? &it->second : nullptr;
}

const ParamDoc* FunctionDocs::findParam(std::string_view func_name,
                                        std::string_view param_name) const noexcept {
    const auto* doc = find(func_name);
    if (doc == nullptr) {
        return nullptr;
    }
    const std::string low = toLowerAscii(param_name);
    for (const auto& p : doc->params) {
        if (toLowerAscii(p.name) == low) {
            return &p;
        }
    }
    return nullptr;
}

}  // namespace avsprism::engine
