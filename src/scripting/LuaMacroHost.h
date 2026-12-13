#pragma once

#include "avs/AvsClip.h"
#include "avs/FrameBuffer.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace avsprism::scripting {

struct MacroHostCallbacks {
    std::function<std::string()> get_text;
    std::function<void(const std::string&)> set_text;
    std::function<void(const std::string&)> insert_text;
    std::function<int()> get_frame;
    std::function<void(int)> seek;
    std::function<std::optional<avs::ClipInfo>()> get_clip_info;
    std::function<std::shared_ptr<const avs::FrameBuffer>()> get_current_frame;
    std::function<void(int, const std::string&)> toggle_bookmark;
    std::function<void(int, int)> add_trim;
    std::function<void()> reload;
};

struct MacroRunResult {
    bool success = false;
    std::string output_log;
    std::string error_message;
};

class LuaMacroHost final {
public:
    explicit LuaMacroHost(std::uint64_t instruction_limit = 2'000'000ULL) noexcept
        : instruction_limit_(instruction_limit) {}

    [[nodiscard]] MacroRunResult runMacro(std::string_view lua_source,
                                          const MacroHostCallbacks& callbacks) const;

private:
    std::uint64_t instruction_limit_ = 2'000'000ULL;
};

}  // namespace avsprism::scripting
