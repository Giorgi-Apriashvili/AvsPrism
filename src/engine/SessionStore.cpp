#include "engine/SessionStore.h"

#include <charconv>
#include <cstdlib>
#include <fstream>
#include <sstream>

#ifdef _WIN32
#include <windows.h>
#endif

namespace avsprism::engine {

namespace {

constexpr std::string_view kMagicHeader = "AVSPRISM_SESSION_V1";

std::string pathToUtf8(const std::filesystem::path& p) {
    const auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

std::filesystem::path utf8ToPath(std::string_view s) {
    return std::filesystem::path(
        std::u8string(reinterpret_cast<const char8_t*>(s.data()), s.size()));
}

void writeField(std::ostream& os, std::string_view key, std::string_view val) {
    os << key << ' ' << val.size() << '\n';
    if (!val.empty()) {
        os.write(val.data(), static_cast<std::streamsize>(val.size()));
    }
    os << '\n';
}

bool readField(std::istream& is, std::string& out_key, std::string& out_val) {
    std::string header;
    while (std::getline(is, header)) {
        if (!header.empty() && header.back() == '\r') {
            header.pop_back();
        }
        if (!header.empty()) {
            break;
        }
    }
    if (header.empty()) {
        return false;
    }
    const auto sp = header.find(' ');
    if (sp == std::string::npos) {
        return false;
    }
    out_key = header.substr(0, sp);
    std::size_t len = 0;
    const std::string_view len_sv(header.data() + sp + 1, header.size() - sp - 1);
    const auto [ptr, ec] = std::from_chars(len_sv.data(), len_sv.data() + len_sv.size(), len);
    if (ec != std::errc{} || len > 64ULL * 1024ULL * 1024ULL) {
        return false;
    }
    out_val.resize(len);
    if (len > 0) {
        is.read(out_val.data(), static_cast<std::streamsize>(len));
        if (static_cast<std::size_t>(is.gcount()) != len) {
            return false;
        }
    }
    // Consume trailing newline
    if (is.peek() == '\r') {
        (void)is.get();
    }
    if (is.peek() == '\n') {
        (void)is.get();
    }
    return true;
}

int parseIntOr(std::string_view s, int fallback = 0) noexcept {
    int v = fallback;
    (void)std::from_chars(s.data(), s.data() + s.size(), v);
    return v;
}

}  // namespace

std::filesystem::path SessionStore::defaultSessionPath() {
#ifdef _WIN32
    wchar_t buf[MAX_PATH]{};
    const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", buf, MAX_PATH);
    if (n > 0 && n < MAX_PATH) {
        return std::filesystem::path(buf) / "AvsPrism" / "session.avsprism";
    }
#endif
    return std::filesystem::temp_directory_path() / "AvsPrism" / "session.avsprism";
}

std::expected<void, std::string> SessionStore::save(const std::filesystem::path& path,
                                                    const SessionSnapshot& snapshot) {
    std::error_code ec;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), ec);
    }

    auto tmp_path = path;
    tmp_path += ".tmp";

    {
        std::ofstream out(tmp_path, std::ios::binary | std::ios::trunc);
        if (!out) {
            return std::unexpected("Failed to open temporary session file for writing");
        }
        out << kMagicHeader << '\n';
        writeField(out, "THEME", snapshot.dark_theme ? "dark" : "light");
        writeField(out, "ACTIVE_TAB", std::to_string(snapshot.active_tab_index));
        for (const auto& d : snapshot.autoload_dirs) {
            writeField(out, "AUTOLOAD", pathToUtf8(d));
        }
        for (const auto& t : snapshot.tabs) {
            writeField(out, "TAB_BEGIN", t.title);
            writeField(out, "TAB_PATH", pathToUtf8(t.file_path));
            writeField(out, "TAB_FRAME", std::to_string(t.current_frame));
            writeField(out, "TAB_DIRTY", t.dirty ? "1" : "0");
            writeField(out, "TAB_SCRIPT", t.script_text);
            writeField(out, "TAB_END", "");
        }
        out.flush();
        if (!out) {
            return std::unexpected("Failed while flushing session snapshot");
        }
    }

#ifdef _WIN32
    if (!MoveFileExW(tmp_path.c_str(), path.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        return std::unexpected("Atomic MoveFileExW replace failed for session store");
    }
#else
    std::filesystem::rename(tmp_path, path, ec);
    if (ec) {
        return std::unexpected("Failed to atomically replace session file");
    }
#endif
    return {};
}

std::expected<SessionSnapshot, std::string> SessionStore::load(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return std::unexpected("Session file not found");
    }

    std::string magic;
    if (!std::getline(in, magic)) {
        return std::unexpected("Empty session file");
    }
    if (!magic.empty() && magic.back() == '\r') {
        magic.pop_back();
    }
    if (magic != kMagicHeader) {
        return std::unexpected("Unsupported session snapshot format");
    }

    SessionSnapshot snap;
    SavedTabState* cur_tab = nullptr;
    std::string key;
    std::string val;
    while (readField(in, key, val)) {
        if (key == "THEME") {
            snap.dark_theme = (val != "light");
        } else if (key == "ACTIVE_TAB") {
            snap.active_tab_index = parseIntOr(val, 0);
        } else if (key == "AUTOLOAD") {
            snap.autoload_dirs.push_back(utf8ToPath(val));
        } else if (key == "TAB_BEGIN") {
            snap.tabs.push_back(SavedTabState{.title = val});
            cur_tab = &snap.tabs.back();
        } else if (key == "TAB_PATH" && cur_tab != nullptr) {
            cur_tab->file_path = utf8ToPath(val);
        } else if (key == "TAB_FRAME" && cur_tab != nullptr) {
            cur_tab->current_frame = parseIntOr(val, 0);
        } else if (key == "TAB_DIRTY" && cur_tab != nullptr) {
            cur_tab->dirty = (val == "1");
        } else if (key == "TAB_SCRIPT" && cur_tab != nullptr) {
            cur_tab->script_text = val;
        } else if (key == "TAB_END") {
            cur_tab = nullptr;
        }
    }
    return snap;
}

}  // namespace avsprism::engine
