#pragma once

#include "avs/PluginCatalog.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace avsprism::engine {

enum class AvsStyleId : std::uint8_t {
    Default = 0,
    Comment = 1,
    Number = 2,
    String = 3,
    Keyword = 4,
    InternalFilter = 5,
    PluginFilter = 6,
    ScriptFunction = 7,
    Operator = 8,
    SliderTag = 9,
    Identifier = 10,
};

struct LexResult {
    std::vector<std::uint8_t> styles;  // 1 style byte per UTF-8 input byte
    std::vector<int> line_fold_levels; // base level + SC_FOLDLEVELHEADERFLAG bit (0x2000)
};

class AvsLexer final {
public:
    static constexpr int kFoldBase = 0x0400;
    static constexpr int kFoldHeaderFlag = 0x2000;

    void setCatalogFunctions(const std::vector<avs::FunctionSignature>& signatures);

    [[nodiscard]] LexResult lex(std::string_view utf8_source) const;

private:
    std::unordered_map<std::string, AvsStyleId> symbol_styles_;
};

}  // namespace avsprism::engine
