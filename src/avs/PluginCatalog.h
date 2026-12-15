#pragma once

#include "avs/AvsEnvironment.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace avsprism::avs {

enum class FunctionSource : std::uint8_t {
    Internal = 0,
    Plugin,
    AutoloadScript,
    LocalScript,
};

enum class ParamType : std::uint8_t {
    Any = 0,
    Clip,
    Int,
    Float,
    String,
    Bool,
    Func,
    Array,
};

enum class ParamArity : std::uint8_t {
    Single = 0,
    ZeroOrMore,
    OneOrMore,
};

struct FunctionParam {
    std::string name;
    ParamType type = ParamType::Any;
    ParamArity arity = ParamArity::Single;
    bool is_named = false;
    std::string default_value;

    [[nodiscard]] std::string formatDisplay() const;
};

struct FunctionSignature {
    std::string name;
    std::string raw_params;
    FunctionSource source = FunctionSource::Internal;
    std::string origin_file;
    std::filesystem::path origin_path;
    int definition_line = 0;    // 1-based line number (0 = unknown / native binary)
    int definition_column = 1;  // 1-based column of function name
    std::string doc_comment;    // Leading '#' doc comment block above definition
    std::vector<FunctionParam> params;

    [[nodiscard]] bool acceptsLeadingClip() const noexcept;
    [[nodiscard]] std::string formatSignature() const;
};

[[nodiscard]] std::string_view paramTypeName(ParamType type) noexcept;
[[nodiscard]] std::vector<FunctionParam> parseAvsParamString(std::string_view raw_params);
[[nodiscard]] std::vector<FunctionSignature> parseAvsiFunctions(
    std::string_view source_text, std::string_view origin_file = {},
    const std::filesystem::path& origin_path = {});

class PluginCatalog final {
public:
    void clear() noexcept;

    // Populates internal functions, loaded plugins, and autoloaded .avsi functions.
    void populateFromEnvironment(const AvsEnvironment& env);

    // Discovers newly registered plugin functions (e.g. after LoadPlugin / Import).
    // Returns the list of newly discovered signatures.
    std::vector<FunctionSignature> mergeFromEnvironment(const AvsEnvironment& env);

    void scanAvsiFile(const std::filesystem::path& file_path);
    bool addSignature(FunctionSignature sig) { return addOrUpdate(std::move(sig)); }

    [[nodiscard]] const FunctionSignature* find(std::string_view name) const noexcept;
    [[nodiscard]] const std::vector<FunctionSignature>& all() const noexcept { return entries_; }

    [[nodiscard]] std::size_t internalCount() const noexcept { return internal_count_; }
    [[nodiscard]] std::size_t pluginCount() const noexcept { return plugin_count_; }
    [[nodiscard]] std::size_t scriptFunctionCount() const noexcept { return script_count_; }

private:
    bool addOrUpdate(FunctionSignature sig);
    void indexFunctionList(const AvsEnvironment& env, std::string_view space_separated_names,
                           FunctionSource source, std::vector<FunctionSignature>* newly_added);

    std::vector<FunctionSignature> entries_;
    std::unordered_map<std::string, std::size_t> name_index_;  // lower-case key -> entries_ index
    std::size_t internal_count_ = 0;
    std::size_t plugin_count_ = 0;
    std::size_t script_count_ = 0;
};

}  // namespace avsprism::avs
