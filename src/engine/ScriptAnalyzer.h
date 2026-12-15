#pragma once

#include "avs/PluginCatalog.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace avsprism::engine {

enum class CursorKind : std::uint8_t {
    Identifier = 0,
    OopMember,
    StringPath,
    SliderTag,
    Comment,
};

struct LocalVariable {
    std::string name;
    avs::ParamType inferred_type = avs::ParamType::Any;
    int line = 1;
    int column = 1;
    bool is_global = false;
};

struct ImportDirective {
    std::string raw_path;
    int line = 1;
    std::size_t path_start = 0;  // byte offset of first char inside quotes
    std::size_t path_end = 0;    // byte offset of closing quote
};

struct ScriptCallContext {
    std::string callee_name;
    bool is_oop_call = false;
    int active_arg_index = 0;         // 0-based explicit arg index (add +1 for OOP implicit clip)
    std::string active_named_param;   // non-empty when cursor is after "param="
    std::vector<std::string> used_named_params;
};

struct CursorContext {
    CursorKind kind = CursorKind::Identifier;
    std::string prefix;
    std::size_t replace_start = 0;
    std::size_t replace_end = 0;
    std::optional<ScriptCallContext> active_call;
    std::string string_callee;  // enclosing function name when kind == StringPath
};

struct ScriptAnalysis {
    std::vector<avs::FunctionSignature> local_functions;
    std::vector<LocalVariable> variables;
    std::vector<std::string> load_plugin_paths;
    std::vector<std::string> import_paths;
    std::vector<ImportDirective> import_directives;
};

class ScriptAnalyzer final {
public:
    [[nodiscard]] static ScriptAnalysis analyze(std::string_view script_utf8);
    [[nodiscard]] static CursorContext analyzeCursor(std::string_view script_utf8,
                                                     std::size_t cursor_byte_offset);
};

}  // namespace avsprism::engine
