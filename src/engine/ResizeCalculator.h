#pragma once

#include "engine/CropAnalyzer.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace avsprism::engine {

struct RationalPar {
    int num = 1;
    int den = 1;

    bool operator==(const RationalPar&) const noexcept = default;
    [[nodiscard]] RationalPar reduced() const noexcept;
    [[nodiscard]] double value() const noexcept {
        return (den > 0 && num > 0) ? (static_cast<double>(num) / static_cast<double>(den)) : 1.0;
    }
};

struct ParPreset {
    std::string_view name;
    RationalPar par;
};

struct ResizeCalcInput {
    int width = 1920;
    int height = 1080;
    RationalPar par{1, 1};
};

struct ResizeCalcConfig {
    int target_par_num = 1;
    int target_par_den = 1;
    int block_w = 16;
    int block_h = 16;
    int min_percent = 25;
    int max_percent = 200;
    double max_ar_error_pct = 0.3;
    std::string resize_template = "LanczosResize(%width%, %height%)";

    bool operator==(const ResizeCalcConfig&) const noexcept = default;

    [[nodiscard]] RationalPar targetPar() const noexcept {
        return RationalPar{target_par_num, target_par_den};
    }
};

struct ResizeCandidate {
    int width = 0;
    int height = 0;
    double scale_percent = 100.0;
    double ar_error_pct = 0.0;         // absolute % error (matches AvsPmod display)
    double signed_ar_error_pct = 0.0;  // signed % error
    std::int64_t pixel_count = 0;
    bool within_error_limit = true;
};

struct D2vAspectInfo {
    int width = 0;
    int height = 0;
    RationalPar par{1, 1};
    std::string aspect_label;
};

struct ResizeScriptEdit {
    std::string updated_script;
    std::string resize_statement;
    std::size_t new_cursor_offset = 0;
    bool script_modified = false;
    bool replaced_existing = false;
};

[[nodiscard]] std::vector<ParPreset> standardParPresets();
[[nodiscard]] std::vector<std::string> standardResizeTemplates();

// Computes exact reduced PAR = (DAR * height) / width.
[[nodiscard]] RationalPar computeParFromDar(int width, int height, int dar_num,
                                            int dar_den) noexcept;

// Parses Picture_Size and Aspect_Ratio from a DGIndex .d2v file.
[[nodiscard]] std::optional<D2vAspectInfo> parseD2vAspectInfo(std::string_view d2v_text);

// Generates all block-aligned resize candidates across [min_percent, max_percent].
[[nodiscard]] std::vector<ResizeCandidate> generateResizeCandidates(
    const ResizeCalcInput& input, const ResizeCalcConfig& config);

// Finds candidate index closest to 100% scale (or closest to target_width if > 0).
[[nodiscard]] int findDefaultResizeCandidateIndex(const std::vector<ResizeCandidate>& candidates,
                                                  int target_width = 0) noexcept;

// Searches backward/forward for the next candidate with ar_error_pct <= max_ar_error_pct.
[[nodiscard]] std::optional<int> findPrevLowErrorCandidate(
    const std::vector<ResizeCandidate>& candidates, int current_index,
    double max_ar_error_pct) noexcept;
[[nodiscard]] std::optional<int> findNextLowErrorCandidate(
    const std::vector<ResizeCandidate>& candidates, int current_index,
    double max_ar_error_pct) noexcept;

// Expands %width% and %height% placeholders in an AviSynth resize template.
[[nodiscard]] std::string formatResizeCommand(std::string_view resize_template, int width,
                                              int height);

// Locates the last uncommented *Resize(...) call in an AviSynth script.
[[nodiscard]] std::optional<std::pair<std::size_t, std::size_t>> findLastResizeCallSpan(
    std::string_view script);

// Inserts/replaces a formatted resize command according to `mode`.
[[nodiscard]] ResizeScriptEdit applyResizeCommandToScript(std::string_view script,
                                                          std::size_t cursor_byte_offset,
                                                          std::string_view resize_command,
                                                          CropInsertMode mode);

}  // namespace avsprism::engine
