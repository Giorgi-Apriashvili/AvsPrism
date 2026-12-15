#pragma once

#include "avs/PluginCatalog.h"
#include "engine/ScriptAnalyzer.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace avsprism::engine {

enum class CompletionKind : std::uint8_t {
    Plugin = 0,
    Internal,
    ScriptFunction,
    NamedParam,
    Variable,
    Keyword,
    FilePath,
    Snippet,
};

struct CompletionItem {
    std::string label;
    std::string insert_text;
    std::string detail;
    std::string origin;
    CompletionKind kind = CompletionKind::Internal;
    int score = 0;
    std::vector<std::size_t> match_positions;
};

struct CompletionResult {
    CursorContext context;
    std::vector<CompletionItem> items;
};

struct CalltipInfo {
    avs::FunctionSignature signature;
    int active_param_index = -1;
    bool is_oop_call = false;
};

// Scores a subsequence fuzzy match (case-insensitive, CamelCase/underscore boundary aware).
// Returns std::nullopt if pattern is not a subsequence of candidate.
[[nodiscard]] std::optional<int> fuzzyScore(std::string_view pattern, std::string_view candidate,
                                            std::vector<std::size_t>* out_positions = nullptr);

class AutocompleteEngine final {
public:
    AutocompleteEngine() = default;

    void setCatalog(avs::PluginCatalog catalog);
    void mergeSignatures(std::span<const avs::FunctionSignature> signatures);

    [[nodiscard]] CompletionResult complete(std::string_view script_utf8,
                                            std::size_t cursor_byte_offset,
                                            const std::filesystem::path& script_dir = {},
                                            std::size_t max_results = 40) const;

    [[nodiscard]] std::optional<CalltipInfo> resolveCalltip(std::string_view script_utf8,
                                                            std::size_t cursor_byte_offset) const;

    [[nodiscard]] std::optional<avs::FunctionSignature> findSignature(std::string_view name) const;
    [[nodiscard]] std::vector<avs::FunctionSignature> snapshotCatalog() const;

private:
    [[nodiscard]] const avs::FunctionSignature* findFunctionLocked(
        std::string_view name, const ScriptAnalysis& analysis) const;

    mutable std::mutex mutex_;
    avs::PluginCatalog catalog_;
};

}  // namespace avsprism::engine
