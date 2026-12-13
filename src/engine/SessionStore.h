#pragma once

#include <expected>
#include <filesystem>
#include <string>
#include <vector>

namespace avsprism::engine {

struct SavedTabState {
    std::string title;
    std::filesystem::path file_path;
    std::string script_text;
    int current_frame = 0;
    bool dirty = false;
};

struct SessionSnapshot {
    bool dark_theme = true;
    int active_tab_index = 0;
    std::vector<std::filesystem::path> autoload_dirs;
    std::vector<SavedTabState> tabs;
};

class SessionStore final {
public:
    [[nodiscard]] static std::filesystem::path defaultSessionPath();

    // Writes the session snapshot atomically (temp file + replace) for crash safety.
    [[nodiscard]] static std::expected<void, std::string> save(
        const std::filesystem::path& path, const SessionSnapshot& snapshot);

    [[nodiscard]] static std::expected<SessionSnapshot, std::string> load(
        const std::filesystem::path& path);
};

}  // namespace avsprism::engine
