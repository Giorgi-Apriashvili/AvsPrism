#pragma once

#include <string>
#include <string_view>

namespace avsprism::avs {

struct ScriptError {
    std::string message;
    std::string raw_message;
    std::string file;
    int line = 0;
    int column = 0;
    bool is_hardware_fault = false;
};

[[nodiscard]] ScriptError parseAvsError(std::string_view raw_error);

}  // namespace avsprism::avs
