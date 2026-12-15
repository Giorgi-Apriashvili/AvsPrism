#pragma once

#include "avs/PluginCatalog.h"
#include "engine/AutocompleteEngine.h"
#include "engine/FunctionDocs.h"
#include "engine/ScriptAnalyzer.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace avsprism::engine {

enum class SymbolKind : std::uint8_t {
    LocalFunction = 0,
    ImportedFunction,
    AutoloadAvsiFunction,
    LocalVariable,
    ImportedGlobalVariable,
    ImportFile,
    InternalFilter,
    PluginFilter,
};

struct DefinitionLocation {
    SymbolKind kind = SymbolKind::LocalFunction;
    std::string symbol_name;
    std::filesystem::path file_path;
    int line = 1;
    int column = 1;
    bool is_current_file = false;
    std::size_t token_start = 0;
    std::size_t token_end = 0;
};

struct HoverParamInfo {
    std::string name;
    std::string type_display;
    std::string default_value;
    std::string range_text;
    std::string description;
};

struct HoverInfo {
    SymbolKind kind = SymbolKind::InternalFilter;
    std::string title;
    std::string badge;
    std::string signature_text;
    avs::FunctionSignature signature;
    std::string summary;
    std::vector<HoverParamInfo> params;
    std::string location_text;
    bool navigable = false;
    std::size_t token_start = 0;
    std::size_t token_end = 0;
};

using OpenBufferReader = std::function<std::optional<std::string>(const std::filesystem::path&)>;

struct NavigationContext {
    std::string_view script_utf8;
    std::filesystem::path current_file_path;
    std::vector<std::filesystem::path> autoload_dirs;
    const AutocompleteEngine* autocomplete = nullptr;
    const FunctionDocs* docs = nullptr;
    // Reads unsaved edits from an already-open tab before falling back to disk.
    OpenBufferReader open_buffer_reader;
};

class SymbolNavigator final {
public:
    struct ImportedScript {
        std::filesystem::path path;
        ScriptAnalysis analysis;
    };

    struct ImportStringSpan {
        std::string raw_path;
        std::size_t start = 0;
        std::size_t end = 0;
    };

    [[nodiscard]] static std::optional<std::filesystem::path> resolveImportPath(
        std::string_view raw_import_path, const std::filesystem::path& base_dir,
        const std::vector<std::filesystem::path>& autoload_dirs = {},
        const OpenBufferReader& open_buffer_reader = {});

    [[nodiscard]] static std::optional<DefinitionLocation> resolveDefinition(
        const NavigationContext& ctx, std::size_t byte_offset);

    [[nodiscard]] static std::optional<HoverInfo> resolveHover(const NavigationContext& ctx,
                                                               std::size_t byte_offset);

    [[nodiscard]] static std::optional<std::string> readScriptBuffer(
        const std::filesystem::path& path, const OpenBufferReader& open_buffer_reader);

    [[nodiscard]] static std::vector<ImportedScript> collectTransitiveImports(
        const NavigationContext& ctx, const ScriptAnalysis& root_analysis);

    [[nodiscard]] static std::optional<avs::FunctionSignature> findAutoloadFunction(
        std::string_view lower_name, const std::vector<std::filesystem::path>& autoload_dirs,
        const OpenBufferReader& open_buffer_reader);

    [[nodiscard]] static std::optional<ImportStringSpan> detectImportStringAt(
        std::string_view script_utf8, std::size_t byte_offset, const CursorContext& cursor);
};

}  // namespace avsprism::engine
