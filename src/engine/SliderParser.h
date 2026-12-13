#pragma once

#include "avs/PluginCatalog.h"
#include "engine/FunctionDocs.h"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace avsprism::engine {

struct SliderDef {
    std::string label;
    std::string group;
    double min_value = 0.0;
    double max_value = 100.0;
    double current_value = 0.0;
    double step = 0.0;  // 0 = auto (1 for int, 10^-decimals for float)
    bool is_float = false;
    int decimals = 0;
    char rescale_mode = '\0';  // '\0', '+', or '-'

    std::size_t tag_start = 0;
    std::size_t tag_end = 0;
    std::size_t value_start = 0;
    std::size_t value_end = 0;
};

struct ToggleDef {
    std::string name;
    std::string group;
    std::string radio_group;  // non-empty for "[<Group/Option=1>]"
    std::string option_label;
    bool enabled = true;

    std::size_t open_start = 0;
    std::size_t open_end = 0;
    std::size_t body_start = 0;
    std::size_t body_end = 0;
    std::size_t close_start = 0;
    std::size_t close_end = 0;
    std::size_t flag_start = 0;  // byte offset of '0'/'1', or open_end - 2 if omitted
    bool has_explicit_flag = false;
};

struct SeparatorDef {
    std::string title;
    std::size_t tag_start = 0;
    std::size_t tag_end = 0;
};

struct ParsedSliders {
    std::vector<SliderDef> sliders;
    std::vector<ToggleDef> toggles;
    std::vector<SeparatorDef> separators;

    [[nodiscard]] bool empty() const noexcept {
        return sliders.empty() && toggles.empty();
    }
};

class SliderParser final {
public:
    [[nodiscard]] static ParsedSliders parse(std::string_view script_utf8);

    // Converts AvsPmod slider/toggle/separator tags into valid AviSynth+ script text
    // while strictly preserving 1:1 line numbers for error reporting.
    [[nodiscard]] static std::string preprocessForAviSynth(std::string_view script_utf8);

    // Updates a numeric slider's current value in-place, preserving formatting & suffix.
    [[nodiscard]] static std::string updateSliderValue(std::string_view script_utf8,
                                                       std::size_t slider_index,
                                                       double new_value);

    // Enables/disables a toggle block (and switches radio siblings when radio_group is non-empty).
    [[nodiscard]] static std::string setToggleEnabled(std::string_view script_utf8,
                                                      std::size_t toggle_index, bool enabled);

    // Formats a numeric value using the slider's int/float precision and optional step quantization.
    [[nodiscard]] static std::string formatSliderValue(const SliderDef& def, double value);

    // Generates an AviSynth filter call with AvsPmod slider tags for numeric parameters.
    [[nodiscard]] static std::string generateSliderCall(const avs::FunctionSignature& sig,
                                                        const FunctionDoc* doc = nullptr);
};

}  // namespace avsprism::engine
