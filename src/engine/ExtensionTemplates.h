#pragma once

#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace avsprism::engine {

struct ExtensionTemplateEntry {
    std::string extension;  // Lowercase without leading dot, or "*" for default fallback
    std::string tmpl;       // Multi-line AviSynth template using '\n' line endings

    [[nodiscard]] bool operator==(const ExtensionTemplateEntry&) const = default;
};

struct ExtensionTemplateSet {
    std::vector<ExtensionTemplateEntry> entries;
    bool customized = false;

    [[nodiscard]] static ExtensionTemplateSet defaults();
    [[nodiscard]] static std::string normalizeExtension(std::string_view ext);

    [[nodiscard]] const ExtensionTemplateEntry* findForExtension(std::string_view ext) const noexcept;
    [[nodiscard]] const ExtensionTemplateEntry* resolveForPath(
        const std::filesystem::path& file_path) const noexcept;

    // Inserts or updates the template for `ext`. Returns false if `ext` is invalid.
    bool setTemplate(std::string_view ext, std::string tmpl);
    bool removeExtension(std::string_view ext);
    void sortEntries();

    [[nodiscard]] bool operator==(const ExtensionTemplateSet&) const = default;
};

struct TemplateExpandOptions {
    std::filesystem::path file_path;
    std::filesystem::path script_dir;
    bool search_filesystem = true;
};

struct TemplateExpandResult {
    std::string expanded_text;
    std::string matched_extension;
    bool used_default_fallback = false;
    bool had_unmatched_glob = false;
};

struct TemplateInsertResult {
    std::string updated_script;
    std::size_t new_caret_offset = 0;
};

[[nodiscard]] bool matchWildcardCaseInsensitive(std::string_view pattern,
                                                std::string_view text) noexcept;

[[nodiscard]] TemplateExpandResult expandExtensionTemplate(
    std::string_view tmpl, const TemplateExpandOptions& options);

[[nodiscard]] TemplateExpandResult expandTemplateForFile(
    const ExtensionTemplateSet& templates, const TemplateExpandOptions& options);

[[nodiscard]] TemplateInsertResult insertTemplateIntoScript(std::string_view current_script,
                                                            std::size_t insert_offset,
                                                            std::string_view expanded_text);

[[nodiscard]] std::string escapeTemplateForIni(std::string_view tmpl);
[[nodiscard]] std::string unescapeTemplateFromIni(std::string_view escaped);

}  // namespace avsprism::engine
