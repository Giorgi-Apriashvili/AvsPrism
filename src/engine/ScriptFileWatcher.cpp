#include "engine/ScriptFileWatcher.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <fstream>
#include <memory>
#include <sstream>
#include <unordered_set>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace avsprism::engine {

namespace {

using Clock = std::chrono::steady_clock;

std::string pathToUtf8(const std::filesystem::path& p) {
    const auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

#ifdef _WIN32
constexpr DWORD kNotifyFilter = FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE |
                                FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_CREATION;

std::wstring toLowerWide(std::wstring_view in) {
    if (in.empty()) return {};
    const int needed = LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE, in.data(),
                                     static_cast<int>(in.size()), nullptr, 0, nullptr, nullptr, 0);
    if (needed <= 0) {
        std::wstring fb(in);
        for (wchar_t& ch : fb) {
            if (ch >= L'A' && ch <= L'Z') ch = static_cast<wchar_t>(ch - L'A' + L'a');
        }
        return fb;
    }
    std::wstring out(static_cast<std::size_t>(needed), L'\0');
    LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE, in.data(), static_cast<int>(in.size()),
                  out.data(), needed, nullptr, nullptr, 0);
    return out;
}

struct FileStat {
    std::uint64_t write_ticks = 0;
    std::uint64_t size = 0;
    bool exists = false;
};

std::uint64_t fileTimeToU64(const FILETIME& ft) noexcept {
    return (static_cast<std::uint64_t>(ft.dwHighDateTime) << 32) |
           static_cast<std::uint64_t>(ft.dwLowDateTime);
}

FileStat queryFileStat(const std::filesystem::path& path) noexcept {
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data) ||
        (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        return {};
    }
    return FileStat{
        .write_ticks = fileTimeToU64(data.ftLastWriteTime),
        .size = (static_cast<std::uint64_t>(data.nFileSizeHigh) << 32) |
                static_cast<std::uint64_t>(data.nFileSizeLow),
        .exists = true,
    };
}

struct SharedReadResult {
    bool opened = false;
    bool retryable_error = false;
    std::string bytes;
    FileStat stat;
};

SharedReadResult readFileSharedDetailed(const std::filesystem::path& path) noexcept {
    SharedReadResult res;
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        const DWORD err = GetLastError();
        res.retryable_error = (err == ERROR_SHARING_VIOLATION || err == ERROR_LOCK_VIOLATION ||
                               err == ERROR_ACCESS_DENIED || err == ERROR_FILE_NOT_FOUND ||
                               err == ERROR_PATH_NOT_FOUND);
        return res;
    }

    BY_HANDLE_FILE_INFORMATION info{};
    if (GetFileInformationByHandle(h, &info)) {
        res.stat.exists = true;
        res.stat.write_ticks = fileTimeToU64(info.ftLastWriteTime);
        res.stat.size = (static_cast<std::uint64_t>(info.nFileSizeHigh) << 32) |
                        static_cast<std::uint64_t>(info.nFileSizeLow);
    }

    constexpr std::uint64_t kMaxScriptBytes = 32ULL * 1024ULL * 1024ULL;
    res.bytes.reserve(static_cast<std::size_t>(std::min(res.stat.size, kMaxScriptBytes)));
    std::array<char, 16384> chunk{};
    bool read_ok = true;
    while (res.bytes.size() < kMaxScriptBytes) {
        DWORD got = 0;
        if (!ReadFile(h, chunk.data(), static_cast<DWORD>(chunk.size()), &got, nullptr)) {
            const DWORD err = GetLastError();
            res.retryable_error = (err == ERROR_LOCK_VIOLATION || err == ERROR_SHARING_VIOLATION);
            read_ok = false;
            break;
        }
        if (got == 0) break;
        res.bytes.append(chunk.data(), static_cast<std::size_t>(got));
    }
    CloseHandle(h);
    if (read_ok) {
        res.opened = true;
        res.stat.exists = true;
        res.stat.size = res.bytes.size();
    } else {
        res.bytes.clear();
    }
    return res;
}

struct WatchedEntry {
    std::filesystem::path original_path;
    std::string dir_key;
    std::wstring filename_lower;
    std::string last_content;
    std::uint64_t last_write_ticks = 0;
    std::uint64_t last_disk_size = 0;
    bool has_baseline = false;
    bool pending_check = false;
    int retry_count = 0;
    Clock::time_point due_time{};
};

struct DirWatch {
    std::filesystem::path dir_path;
    HANDLE handle = INVALID_HANDLE_VALUE;
    OVERLAPPED overlapped{};
    std::array<std::uint64_t, 2048> buffer{};
    bool armed = false;
};

void closeDirWatch(DirWatch& dw) noexcept {
    if (dw.handle != INVALID_HANDLE_VALUE) {
        if (dw.armed) {
            CancelIoEx(dw.handle, &dw.overlapped);
            DWORD ignored = 0;
            GetOverlappedResult(dw.handle, &dw.overlapped, &ignored, TRUE);
            dw.armed = false;
        }
        CloseHandle(dw.handle);
        dw.handle = INVALID_HANDLE_VALUE;
    }
    if (dw.overlapped.hEvent != nullptr) {
        CloseHandle(dw.overlapped.hEvent);
        dw.overlapped.hEvent = nullptr;
    }
}

bool armDirWatch(DirWatch& dw) noexcept {
    if (dw.handle == INVALID_HANDLE_VALUE || dw.overlapped.hEvent == nullptr) return false;
    HANDLE ev = dw.overlapped.hEvent;
    ResetEvent(ev);
    dw.overlapped = OVERLAPPED{};
    dw.overlapped.hEvent = ev;
    const BOOL ok = ReadDirectoryChangesW(
        dw.handle, dw.buffer.data(), static_cast<DWORD>(dw.buffer.size() * sizeof(std::uint64_t)),
        FALSE, kNotifyFilter, nullptr, &dw.overlapped, nullptr);
    dw.armed = (ok != FALSE) || (GetLastError() == ERROR_IO_PENDING);
    return dw.armed;
}

std::unique_ptr<DirWatch> openDirWatch(const std::filesystem::path& dir_path) {
    HANDLE h = CreateFileW(dir_path.c_str(), FILE_LIST_DIRECTORY,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED,
                           nullptr);
    if (h == INVALID_HANDLE_VALUE) return nullptr;
    HANDLE ev = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (ev == nullptr) {
        CloseHandle(h);
        return nullptr;
    }
    auto dw = std::make_unique<DirWatch>();
    dw->dir_path = dir_path;
    dw->handle = h;
    dw->overlapped.hEvent = ev;
    if (!armDirWatch(*dw)) {
        closeDirWatch(*dw);
        return nullptr;
    }
    return dw;
}
#endif

}  // namespace

ScriptFileWatcher::ScriptFileWatcher(ScriptFileWatcherConfig config, Callback callback)
    : config_(config), callback_(std::move(callback)) {
#ifdef _WIN32
    wake_event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (wake_event_ != nullptr) {
        worker_ = std::jthread([this]() { workerLoop(); });
    }
#endif
}

ScriptFileWatcher::~ScriptFileWatcher() { stop(); }

void ScriptFileWatcher::setCallback(Callback callback) {
    std::scoped_lock lock(mutex_);
    callback_ = std::move(callback);
}

void ScriptFileWatcher::setWatchedPaths(const std::vector<std::filesystem::path>& paths) {
    {
        std::scoped_lock lock(mutex_);
        desired_paths_ = paths;
        paths_dirty_ = true;
    }
    wakeWorker();
}

void ScriptFileWatcher::recordDiskContent(const std::filesystem::path& path,
                                          std::string content_utf8) {
    const std::string key = normalizePathKey(path);
    if (key.empty()) return;
    {
        std::scoped_lock lock(mutex_);
        pending_records_[key] = std::move(content_utf8);
    }
    wakeWorker();
}

void ScriptFileWatcher::requestRescan() noexcept {
    {
        std::scoped_lock lock(mutex_);
        rescan_requested_ = true;
    }
    wakeWorker();
}

void ScriptFileWatcher::stop() noexcept {
    {
        std::scoped_lock lock(mutex_);
        stopping_ = true;
        callback_ = nullptr;
    }
    wakeWorker();
    if (worker_.joinable()) worker_.join();
#ifdef _WIN32
    if (wake_event_ != nullptr) {
        CloseHandle(static_cast<HANDLE>(wake_event_));
        wake_event_ = nullptr;
    }
#endif
}

std::string ScriptFileWatcher::normalizePathKey(const std::filesystem::path& path) {
    if (path.empty()) return {};
    std::error_code ec;
    auto norm = std::filesystem::weakly_canonical(path, ec);
    if (ec) norm = path.lexically_normal();
    norm.make_preferred();
    std::string key = pathToUtf8(norm);
    std::transform(key.begin(), key.end(), key.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return key;
}

std::optional<std::string> ScriptFileWatcher::readFileBytesShared(
    const std::filesystem::path& path) noexcept {
    if (path.empty()) return std::nullopt;
#ifdef _WIN32
    const auto res = readFileSharedDetailed(path);
    return res.opened ? std::optional<std::string>(res.bytes) : std::nullopt;
#else
    std::ifstream in(path, std::ios::binary);
    if (!in) return std::nullopt;
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
#endif
}

void ScriptFileWatcher::wakeWorker() noexcept {
#ifdef _WIN32
    if (wake_event_ != nullptr) SetEvent(static_cast<HANDLE>(wake_event_));
#endif
}

void ScriptFileWatcher::workerLoop() {
#ifdef _WIN32
    std::unordered_map<std::string, WatchedEntry> watched;
    std::unordered_map<std::string, std::string> staged_records;
    std::unordered_map<std::string, std::unique_ptr<DirWatch>> dir_watches;

    auto reconcileWatches = [&](const std::vector<std::filesystem::path>& desired) {
        std::unordered_set<std::string> keep_files;
        std::unordered_map<std::string, std::filesystem::path> needed_dirs;
        for (const auto& p : desired) {
            const std::string key = normalizePathKey(p);
            if (key.empty() || !keep_files.insert(key).second) continue;
            const auto parent = p.parent_path();
            const std::string dir_key = normalizePathKey(parent);
            if (!dir_key.empty()) needed_dirs.try_emplace(dir_key, parent);
            auto it = watched.find(key);
            if (it == watched.end()) {
                WatchedEntry entry;
                entry.original_path = p;
                entry.dir_key = dir_key;
                entry.filename_lower = toLowerWide(p.filename().wstring());
                if (auto sit = staged_records.find(key); sit != staged_records.end()) {
                    entry.last_content = std::move(sit->second);
                    entry.has_baseline = true;
                    staged_records.erase(sit);
                    if (const auto st = queryFileStat(p); st.exists) {
                        entry.last_write_ticks = st.write_ticks;
                        entry.last_disk_size = st.size;
                    }
                } else if (const auto initial = readFileSharedDetailed(p); initial.opened) {
                    entry.last_content = initial.bytes;
                    entry.last_write_ticks = initial.stat.write_ticks;
                    entry.last_disk_size = initial.stat.size;
                    entry.has_baseline = true;
                }
                watched.emplace(key, std::move(entry));
            } else {
                it->second.original_path = p;
                it->second.dir_key = dir_key;
            }
        }
        std::erase_if(watched, [&](const auto& kv) { return !keep_files.contains(kv.first); });
        for (auto it = dir_watches.begin(); it != dir_watches.end();) {
            if (!needed_dirs.contains(it->first)) {
                closeDirWatch(*it->second);
                it = dir_watches.erase(it);
            } else {
                ++it;
            }
        }
        constexpr std::size_t kMaxDirWatches = MAXIMUM_WAIT_OBJECTS - 1;
        for (const auto& [dkey, dpath] : needed_dirs) {
            if (dir_watches.size() >= kMaxDirWatches) break;
            if (!dir_watches.contains(dkey)) {
                if (auto dw = openDirWatch(dpath)) dir_watches.emplace(dkey, std::move(dw));
            }
        }
    };

    auto scheduleDirEvents = [&](const std::string& dir_key, DirWatch& dw, DWORD bytes) {
        const auto now = Clock::now();
        auto markEntry = [&](WatchedEntry& e) {
            e.pending_check = true;
            e.retry_count = 0;
            e.due_time = now + config_.settle_delay;
        };
        if (bytes == 0) {
            for (auto& [_, e] : watched) {
                if (e.dir_key == dir_key) markEntry(e);
            }
            return;
        }
        const auto* base = reinterpret_cast<const std::uint8_t*>(dw.buffer.data());
        for (std::size_t off = 0; off < static_cast<std::size_t>(bytes);) {
            const auto* info = reinterpret_cast<const FILE_NOTIFY_INFORMATION*>(base + off);
            const std::wstring lower =
                toLowerWide(std::wstring_view(info->FileName, info->FileNameLength / sizeof(wchar_t)));
            for (auto& [_, e] : watched) {
                if (e.dir_key == dir_key && e.filename_lower == lower) markEntry(e);
            }
            if (info->NextEntryOffset == 0) break;
            off += info->NextEntryOffset;
        }
    };

    while (true) {
        bool do_stop = false;
        bool do_reconcile = false;
        bool do_rescan = false;
        std::vector<std::filesystem::path> desired_copy;
        std::unordered_map<std::string, std::string> records_copy;
        Callback cb_copy;
        {
            std::scoped_lock lock(mutex_);
            do_stop = stopping_;
            if (paths_dirty_) {
                desired_copy = desired_paths_;
                paths_dirty_ = false;
                do_reconcile = true;
            }
            if (!pending_records_.empty()) records_copy.swap(pending_records_);
            if (rescan_requested_) {
                do_rescan = true;
                rescan_requested_ = false;
            }
            cb_copy = callback_;
        }
        if (do_stop) break;
        if (do_reconcile) reconcileWatches(desired_copy);
        for (auto& [key, content] : records_copy) {
            if (auto it = watched.find(key); it != watched.end()) {
                it->second.last_content = std::move(content);
                it->second.has_baseline = true;
                it->second.pending_check = false;
                it->second.retry_count = 0;
                if (const auto st = queryFileStat(it->second.original_path); st.exists) {
                    it->second.last_write_ticks = st.write_ticks;
                    it->second.last_disk_size = st.size;
                }
            } else {
                staged_records[key] = std::move(content);
            }
        }
        if (do_rescan) {
            const auto now = Clock::now();
            for (auto& [_, e] : watched) {
                const auto st = queryFileStat(e.original_path);
                if (st.exists && (!e.has_baseline || st.write_ticks != e.last_write_ticks ||
                                  st.size != e.last_disk_size)) {
                    e.pending_check = true;
                    e.retry_count = 0;
                    e.due_time = now;
                }
            }
        }

        const auto now = Clock::now();
        std::vector<FileChangeEvent> to_emit;
        for (auto& [_, e] : watched) {
            if (!e.pending_check || now < e.due_time) continue;
            auto read = readFileSharedDetailed(e.original_path);
            if (!read.opened) {
                if (read.retryable_error && e.retry_count < config_.max_retries) {
                    ++e.retry_count;
                    e.due_time = now + config_.retry_delay;
                } else {
                    e.pending_check = false;
                    e.retry_count = 0;
                }
                continue;
            }
            if (read.bytes.empty() && e.has_baseline && !e.last_content.empty() &&
                e.retry_count == 0) {
                e.retry_count = 1;
                e.due_time = now + config_.retry_delay;
                continue;
            }
            e.pending_check = false;
            e.retry_count = 0;
            e.last_write_ticks = read.stat.write_ticks;
            e.last_disk_size = read.stat.size;
            if (!e.has_baseline) {
                e.last_content = std::move(read.bytes);
                e.has_baseline = true;
            } else if (read.bytes != e.last_content) {
                e.last_content = read.bytes;
                to_emit.push_back(FileChangeEvent{e.original_path, std::move(read.bytes)});
            }
        }
        if (cb_copy) {
            for (auto& ev : to_emit) cb_copy(std::move(ev));
        }

        DWORD timeout_ms = INFINITE;
        const auto wait_now = Clock::now();
        for (const auto& [_, e] : watched) {
            if (!e.pending_check) continue;
            const auto rem = (e.due_time > wait_now)
                                 ? std::chrono::duration_cast<std::chrono::milliseconds>(
                                       e.due_time - wait_now)
                                       .count()
                                 : 0LL;
            const DWORD clamped = static_cast<DWORD>(std::clamp<long long>(rem, 1, 60000));
            timeout_ms = (timeout_ms == INFINITE) ? clamped : std::min(timeout_ms, clamped);
        }

        std::vector<HANDLE> handles;
        std::vector<std::string> handle_dir_keys;
        handles.reserve(1 + dir_watches.size());
        handles.push_back(static_cast<HANDLE>(wake_event_));
        for (const auto& [dkey, dw] : dir_watches) {
            if (dw && dw->armed && dw->overlapped.hEvent != nullptr) {
                handles.push_back(dw->overlapped.hEvent);
                handle_dir_keys.push_back(dkey);
            }
        }

        const DWORD wait_rc = WaitForMultipleObjects(static_cast<DWORD>(handles.size()),
                                                     handles.data(), FALSE, timeout_ms);
        if (wait_rc >= WAIT_OBJECT_0 + 1 &&
            wait_rc < WAIT_OBJECT_0 + static_cast<DWORD>(handles.size())) {
            const std::string& dkey = handle_dir_keys[static_cast<std::size_t>(wait_rc - (WAIT_OBJECT_0 + 1))];
            if (auto dit = dir_watches.find(dkey); dit != dir_watches.end() && dit->second) {
                DWORD bytes = 0;
                const BOOL ok = GetOverlappedResult(dit->second->handle, &dit->second->overlapped,
                                                    &bytes, FALSE);
                dit->second->armed = false;
                if (ok != FALSE) {
                    scheduleDirEvents(dkey, *dit->second, bytes);
                    if (!armDirWatch(*dit->second)) {
                        closeDirWatch(*dit->second);
                        dir_watches.erase(dit);
                    }
                } else if (GetLastError() == ERROR_NOTIFY_ENUM_DIR) {
                    scheduleDirEvents(dkey, *dit->second, 0);
                    (void)armDirWatch(*dit->second);
                } else {
                    closeDirWatch(*dit->second);
                    dir_watches.erase(dit);
                }
            }
        }
    }
    for (auto& [_, dw] : dir_watches) {
        if (dw) closeDirWatch(*dw);
    }
#endif
}

}  // namespace avsprism::engine
