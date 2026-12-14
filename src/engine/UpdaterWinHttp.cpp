#include "engine/Updater.h"
#include "version.h"

#include <algorithm>
#include <array>
#include <format>
#include <fstream>

#ifdef _WIN32
#include <windows.h>
#include <winhttp.h>
#endif

namespace avsprism::engine {

#ifdef _WIN32
namespace {

std::wstring utf8ToWide(std::string_view s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(static_cast<std::size_t>(std::max(0, n)), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

struct WinHttpHandle {
    HINTERNET h = nullptr;
    ~WinHttpHandle() {
        if (h) WinHttpCloseHandle(h);
    }
    WinHttpHandle() = default;
    explicit WinHttpHandle(HINTERNET v) : h(v) {}
    WinHttpHandle(const WinHttpHandle&) = delete;
    WinHttpHandle& operator=(const WinHttpHandle&) = delete;
};

std::expected<void, std::string> httpGet(std::string_view url, std::string_view accept_hdr,
                                         const std::function<bool(const char*, std::size_t)>& sink,
                                         const DownloadProgressFn& on_progress,
                                         std::stop_token stop) {
    const std::wstring wurl = utf8ToWide(url);
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256]{};
    wchar_t path[2048]{};
    uc.lpszHostName = host;
    uc.dwHostNameLength = static_cast<DWORD>(std::size(host));
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = static_cast<DWORD>(std::size(path));
    if (!WinHttpCrackUrl(wurl.c_str(), static_cast<DWORD>(wurl.size()), 0, &uc)) {
        return std::unexpected("Invalid update URL");
    }

    const std::wstring ua = utf8ToWide(std::format("AvsPrism/{}", kVersionString));
    WinHttpHandle session(WinHttpOpen(ua.c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                      WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session.h) return std::unexpected("WinHttpOpen failed");
    WinHttpSetTimeouts(session.h, 10000, 15000, 15000, 30000);

    WinHttpHandle conn(WinHttpConnect(session.h, host, uc.nPort, 0));
    if (!conn.h) return std::unexpected("Could not connect to update server");
    const DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    WinHttpHandle req(WinHttpOpenRequest(conn.h, L"GET", path, nullptr, WINHTTP_NO_REFERER,
                                         WINHTTP_DEFAULT_ACCEPT_TYPES, flags));
    if (!req.h) return std::unexpected("WinHttpOpenRequest failed");
    if (!accept_hdr.empty()) {
        const std::wstring hdr = utf8ToWide(std::format("Accept: {}\r\n", accept_hdr));
        (void)WinHttpAddRequestHeaders(req.h, hdr.c_str(), static_cast<DWORD>(hdr.size()),
                                       WINHTTP_ADDREQ_FLAG_ADD);
    }

    if (!WinHttpSendRequest(req.h, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0,
                            0) ||
        !WinHttpReceiveResponse(req.h, nullptr)) {
        return std::unexpected("Network request failed (check internet connection)");
    }

    DWORD status = 0;
    DWORD status_sz = sizeof(status);
    (void)WinHttpQueryHeaders(req.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                              WINHTTP_HEADER_NAME_BY_INDEX, &status, &status_sz,
                              WINHTTP_NO_HEADER_INDEX);
    if (status == 404) {
        return std::unexpected("No published GitHub releases found yet (HTTP 404)");
    }
    if (status < 200 || status >= 300) {
        return std::unexpected(std::format("Update server returned HTTP {}", status));
    }

    std::uint64_t total_bytes = 0;
    wchar_t cl_buf[64]{};
    DWORD cl_sz = sizeof(cl_buf);
    if (WinHttpQueryHeaders(req.h, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX,
                            cl_buf, &cl_sz, WINHTTP_NO_HEADER_INDEX)) {
        total_bytes = _wcstoui64(cl_buf, nullptr, 10);
    }

    std::uint64_t downloaded = 0;
    std::array<char, 65536> buf{};
    while (true) {
        if (stop.stop_requested()) return std::unexpected("Update cancelled");
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(req.h, &avail)) {
            return std::unexpected("Connection interrupted during download");
        }
        if (avail == 0) break;
        const DWORD chunk = std::min<DWORD>(avail, static_cast<DWORD>(buf.size()));
        DWORD got = 0;
        if (!WinHttpReadData(req.h, buf.data(), chunk, &got)) {
            return std::unexpected("Read failed during download");
        }
        if (got == 0) break;
        if (!sink(buf.data(), got)) {
            return std::unexpected("Failed writing downloaded update data");
        }
        downloaded += got;
        if (on_progress) on_progress(downloaded, total_bytes);
    }
    return {};
}

}  // namespace
#endif

std::expected<ReleaseInfo, std::string> Updater::fetchLatestRelease(std::string_view api_url,
                                                                    std::stop_token stop) {
#ifdef _WIN32
    const std::string url = api_url.empty() ? effectiveApiUrl() : std::string(api_url);
    std::string body;
    auto ok = httpGet(
        url, "application/vnd.github+json",
        [&](const char* data, std::size_t n) {
            if (body.size() + n > 4ULL * 1024ULL * 1024ULL) return false;
            body.append(data, n);
            return true;
        },
        {}, stop);
    if (!ok.has_value()) return std::unexpected(ok.error());
    return parseReleaseJson(body);
#else
    (void)api_url;
    (void)stop;
    return std::unexpected("Auto-updater requires Windows");
#endif
}

std::expected<VerifiedUpdate, std::string> Updater::downloadAndVerify(
    const ReleaseInfo& release, InstallMode mode, const DownloadProgressFn& on_progress,
    std::stop_token stop) {
#ifdef _WIN32
    const std::string target_name = assetName(release.version, mode);
    const ReleaseAsset* target = findAsset(release, target_name);
    if (target == nullptr || target->download_url.empty()) {
        return std::unexpected(
            std::format("Release {} does not contain {}", release.tag, target_name));
    }
    const ReleaseAsset* sums = findAsset(release, kUpdateSumsAssetName);
    if (sums == nullptr || sums->download_url.empty()) {
        return std::unexpected(
            std::format("Release {} is missing {} (refusing unverified update)", release.tag,
                        kUpdateSumsAssetName));
    }

    std::string sums_text;
    if (auto ok = httpGet(
            sums->download_url, "application/octet-stream",
            [&](const char* d, std::size_t n) {
                if (sums_text.size() + n > 256ULL * 1024ULL) return false;
                sums_text.append(d, n);
                return true;
            },
            {}, stop);
        !ok.has_value()) {
        return std::unexpected("Failed to download SHA256SUMS.txt: " + ok.error());
    }

    const auto expected_sha = findSha256(sums_text, target_name);
    if (!expected_sha.has_value()) {
        return std::unexpected(
            std::format("SHA256SUMS.txt does not list checksum for {}", target_name));
    }

    std::error_code ec;
    const auto staging = std::filesystem::temp_directory_path(ec) / "AvsPrism-Update";
    std::filesystem::create_directories(staging, ec);
    const auto payload = staging / target_name;
    {
        std::ofstream out(payload, std::ios::binary | std::ios::trunc);
        if (!out) return std::unexpected("Failed to create temporary update file");
        auto dl = httpGet(
            target->download_url, "application/octet-stream",
            [&](const char* d, std::size_t n) {
                out.write(d, static_cast<std::streamsize>(n));
                return static_cast<bool>(out);
            },
            on_progress, stop);
        if (!dl.has_value()) {
            out.close();
            std::filesystem::remove(payload, ec);
            return std::unexpected(dl.error());
        }
    }

    const auto actual_sha = computeFileSha256(payload);
    if (!actual_sha.has_value() || *actual_sha != *expected_sha) {
        std::filesystem::remove(payload, ec);
        return std::unexpected("SHA-256 checksum mismatch — downloaded update was rejected");
    }
    return VerifiedUpdate{
        .payload_path = payload,
        .sha256_hex = *actual_sha,
        .release = release,
        .mode = mode,
    };
#else
    (void)release;
    (void)mode;
    (void)on_progress;
    (void)stop;
    return std::unexpected("Auto-updater requires Windows");
#endif
}

std::expected<void, std::string> Updater::launchVerifiedUpdate(const VerifiedUpdate& update) {
#ifdef _WIN32
    std::error_code ec;
    const auto log_path = std::filesystem::temp_directory_path(ec) /
                          std::format("AvsPrism-setup-{}.log", formatVersion(update.release.version));
    std::wstring cmdline;
    if (update.mode == InstallMode::Installer) {
        cmdline = std::format(
            L"\"{}\" /VERYSILENT /SUPPRESSMSGBOXES /NORESTART /CLOSEAPPLICATIONS "
            L"/RESTARTAPPLICATIONS /LOG=\"{}\"",
            update.payload_path.wstring(), log_path.wstring());
    } else {
        wchar_t exe_buf[MAX_PATH]{};
        if (GetModuleFileNameW(nullptr, exe_buf, MAX_PATH) == 0) {
            return std::unexpected("Failed to locate AvsPrism executable");
        }
        const auto exe_path = std::filesystem::path(exe_buf);
        const auto install_dir = exe_path.parent_path();
        const auto ps_script = update.payload_path.parent_path() / "apply_portable_update.ps1";
        {
            std::ofstream ps(ps_script, std::ios::binary | std::ios::trunc);
            ps << "param([int]$PidToWait, [string]$ZipPath, [string]$DestDir, [string]$ExePath)\n"
               << "try { Wait-Process -Id $PidToWait -Timeout 20 -ErrorAction SilentlyContinue } catch {}\n"
               << "Start-Sleep -Milliseconds 350\n"
               << "Expand-Archive -Path $ZipPath -DestinationPath $DestDir -Force\n"
               << "Start-Process -FilePath $ExePath -WorkingDirectory $DestDir\n";
        }
        cmdline = std::format(
            L"powershell.exe -NoProfile -WindowStyle Hidden -ExecutionPolicy Bypass -File \"{}\" "
            L"-PidToWait {} -ZipPath \"{}\" -DestDir \"{}\" -ExePath \"{}\"",
            ps_script.wstring(), static_cast<unsigned long>(GetCurrentProcessId()),
            update.payload_path.wstring(), install_dir.wstring(), exe_path.wstring());
    }

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmdline.data(), nullptr, nullptr, FALSE,
                        DETACHED_PROCESS | CREATE_NEW_PROCESS_GROUP, nullptr, nullptr, &si, &pi)) {
        return std::unexpected("Failed to launch verified update process");
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return {};
#else
    (void)update;
    return std::unexpected("Update launch requires Windows");
#endif
}

}  // namespace avsprism::engine
