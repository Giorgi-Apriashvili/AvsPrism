#include "engine/Updater.h"

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <format>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#endif

using namespace avsprism::engine;

#ifdef _WIN32
namespace {

struct LocalHttpServer {
    SOCKET listen_sock = INVALID_SOCKET;
    std::uint16_t port = 0;
    std::unordered_map<std::string, std::pair<int, std::string>> routes;
    std::atomic<bool> stop_flag{false};
    std::jthread thread;

    explicit LocalHttpServer(std::unordered_map<std::string, std::pair<int, std::string>> r)
        : routes(std::move(r)) {
        WSADATA wsa{};
        WSAStartup(MAKEWORD(2, 2), &wsa);
        listen_sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = 0;
        bind(listen_sock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
        int alen = sizeof(addr);
        getsockname(listen_sock, reinterpret_cast<sockaddr*>(&addr), &alen);
        port = ntohs(addr.sin_port);
        listen(listen_sock, 8);

        thread = std::jthread([this]() {
            while (!stop_flag.load()) {
                fd_set fds;
                FD_ZERO(&fds);
                FD_SET(listen_sock, &fds);
                timeval tv{0, 50000};
                if (select(0, &fds, nullptr, nullptr, &tv) <= 0) continue;
                SOCKET c = accept(listen_sock, nullptr, nullptr);
                if (c == INVALID_SOCKET) continue;
                char req[2048]{};
                const int n = recv(c, req, sizeof(req) - 1, 0);
                std::string path = "/";
                if (n > 0) {
                    const std::string_view sv(req, static_cast<std::size_t>(n));
                    const auto s1 = sv.find(' ');
                    const auto s2 = (s1 != std::string_view::npos) ? sv.find(' ', s1 + 1) : s1;
                    if (s1 != std::string_view::npos && s2 != std::string_view::npos) {
                        path = std::string(sv.substr(s1 + 1, s2 - s1 - 1));
                    }
                }
                int code = 404;
                std::string body = "Not Found";
                if (auto it = routes.find(path); it != routes.end()) {
                    code = it->second.first;
                    body = it->second.second;
                }
                const std::string resp = std::format(
                    "HTTP/1.1 {} {}\r\nContent-Length: {}\r\nConnection: close\r\n\r\n{}",
                    code, code == 200 ? "OK" : "Not Found", body.size(), body);
                send(c, resp.data(), static_cast<int>(resp.size()), 0);
                closesocket(c);
            }
        });
    }

    ~LocalHttpServer() {
        stop_flag.store(true);
        if (thread.joinable()) thread.join();
        if (listen_sock != INVALID_SOCKET) closesocket(listen_sock);
        WSACleanup();
    }

    [[nodiscard]] std::string url(std::string_view path) const {
        return std::format("http://127.0.0.1:{}{}", port, path);
    }
};

}  // namespace
#endif

TEST_CASE("Updater parses SemVer tags, GitHub Releases JSON, SHA256SUMS, and validates URLs",
          "[engine][updater]") {
    const auto v1 = Updater::parseVersion("v0.2.0");
    const auto v2 = Updater::parseVersion("0.1.9");
    REQUIRE(v1.has_value());
    REQUIRE(v2.has_value());
    REQUIRE(*v1 > *v2);
    REQUIRE(Updater::formatVersion(*v1) == "0.2.0");
    REQUIRE_FALSE(Updater::parseVersion("v0.2.0-beta.1").has_value());
    REQUIRE_FALSE(Updater::parseVersion("invalid").has_value());
    REQUIRE_FALSE(Updater::parseVersion("").has_value());

    REQUIRE(Updater::assetName(*v1, InstallMode::Installer) ==
            "AvsPrism-0.2.0-windows-x64-setup.exe");
    REQUIRE(Updater::assetName(*v1, InstallMode::Portable) ==
            "AvsPrism-0.2.0-windows-x64.zip");

    REQUIRE(Updater::isTrustedReleaseUrl(
        "https://github.com/Giorgi-Apriashvili/AvsPrism/releases/tag/v0.2.0"));
    REQUIRE_FALSE(Updater::isTrustedReleaseUrl(
        "http://github.com/Giorgi-Apriashvili/AvsPrism/releases/tag/v0.2.0"));
    REQUIRE_FALSE(Updater::isTrustedReleaseUrl("https://evil.example.com/releases/tag/v0.2.0"));
    REQUIRE(Updater::releaseNotesUrl(
                "https://github.com/Giorgi-Apriashvili/AvsPrism/releases/tag/v0.2.0") ==
            "https://github.com/Giorgi-Apriashvili/AvsPrism/releases/tag/v0.2.0");
    REQUIRE(Updater::releaseNotesUrl("https://evil.example.com/bad") == kUpdateReleasesUrl);

    constexpr const char* kSampleJson = R"({
        "tag_name": "v1.2.3",
        "html_url": "https://github.com/Giorgi-Apriashvili/AvsPrism/releases/tag/v1.2.3",
        "body": "### Highlights\n- Faster seeks",
        "assets": [
            {
                "name": "AvsPrism-1.2.3-windows-x64-setup.exe",
                "size": 12345678,
                "url": "https://api.github.com/repos/Giorgi-Apriashvili/AvsPrism/releases/assets/101",
                "browser_download_url": "https://github.com/Giorgi-Apriashvili/AvsPrism/releases/download/v1.2.3/AvsPrism-1.2.3-windows-x64-setup.exe"
            },
            {
                "name": "SHA256SUMS.txt",
                "size": 256,
                "browser_download_url": "https://github.com/Giorgi-Apriashvili/AvsPrism/releases/download/v1.2.3/SHA256SUMS.txt"
            }
        ]
    })";

    const auto rel = Updater::parseReleaseJson(kSampleJson);
    REQUIRE(rel.has_value());
    REQUIRE(rel->version == SemVer{1, 2, 3});
    REQUIRE(rel->assets.size() == 2);
    const auto* setup = Updater::findAsset(*rel, "AvsPrism-1.2.3-windows-x64-setup.exe");
    REQUIRE(setup != nullptr);
    REQUIRE(setup->size_bytes == 12345678);
    REQUIRE(Updater::findAsset(*rel, "nope.zip") == nullptr);
    REQUIRE_FALSE(Updater::parseReleaseJson("{}").has_value());

    const std::string sums =
        "0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF  "
        "AvsPrism-1.2.3-windows-x64-setup.exe\r\n"
        "fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210 *AvsPrism-1.2.3-windows-x64.zip\n";
    REQUIRE(Updater::findSha256(sums, "AvsPrism-1.2.3-windows-x64-setup.exe") ==
            "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef");
    REQUIRE(Updater::findSha256(sums, "AvsPrism-1.2.3-windows-x64.zip") ==
            "fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210");
    REQUIRE_FALSE(Updater::findSha256(sums, "missing.exe").has_value());

    // Windows CNG BCrypt SHA-256 verification against NIST vectors (empty & "abc")
    const auto tmp = std::filesystem::temp_directory_path() / "avsprism_sha256_test.bin";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
    }
    REQUIRE(Updater::computeFileSha256(tmp) ==
            "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        f.write("abc", 3);
    }
    REQUIRE(Updater::computeFileSha256(tmp) ==
            "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    std::filesystem::remove(tmp);
    REQUIRE_FALSE(Updater::computeFileSha256(tmp).has_value());
}

#ifdef _WIN32
TEST_CASE("Updater WinHTTP fetches releases, verifies valid SHA-256, and rejects tampered payloads",
          "[engine][updater][winhttp]") {
    const std::string payload = "AvsPrism-Synthetic-Update-Payload-0123456789";
    const auto tmp = std::filesystem::temp_directory_path() / "avsprism_mock_payload.zip";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        f.write(payload.data(), static_cast<std::streamsize>(payload.size()));
    }
    const auto valid_sha = Updater::computeFileSha256(tmp);
    std::filesystem::remove(tmp);
    REQUIRE(valid_sha.has_value());

    LocalHttpServer srv({});
    const std::string zip_name = "AvsPrism-9.9.9-windows-x64.zip";
    const std::string good_json = std::format(
        R"({{"tag_name":"v9.9.9","html_url":"https://github.com/Giorgi-Apriashvili/AvsPrism/releases/tag/v9.9.9","assets":[{{"name":"{}","size":{},"browser_download_url":"{}"}},{{"name":"SHA256SUMS.txt","size":100,"browser_download_url":"{}"}}]}})",
        zip_name, payload.size(), srv.url("/good.zip"), srv.url("/good_sums.txt"));
    const std::string bad_json = std::format(
        R"({{"tag_name":"v9.9.9","html_url":"https://github.com/Giorgi-Apriashvili/AvsPrism/releases/tag/v9.9.9","assets":[{{"name":"{}","size":{},"browser_download_url":"{}"}},{{"name":"SHA256SUMS.txt","size":100,"browser_download_url":"{}"}}]}})",
        zip_name, payload.size(), srv.url("/tampered.zip"), srv.url("/good_sums.txt"));

    srv.routes["/latest"] = {200, good_json};
    srv.routes["/bad_latest"] = {200, bad_json};
    srv.routes["/good.zip"] = {200, payload};
    srv.routes["/tampered.zip"] = {200, payload + "X"};
    srv.routes["/good_sums.txt"] = {200, *valid_sha + "  " + zip_name + "\n"};

    // 1. Live fetch + valid SHA-256 verified download
    const auto fetched = Updater::fetchLatestRelease(srv.url("/latest"));
    REQUIRE(fetched.has_value());
    REQUIRE(fetched->version == SemVer{9, 9, 9});

    std::uint64_t reported_bytes = 0;
    const auto verified = Updater::downloadAndVerify(
        *fetched, InstallMode::Portable,
        [&](std::uint64_t got, std::uint64_t) { reported_bytes = got; });
    REQUIRE(verified.has_value());
    REQUIRE(verified->sha256_hex == *valid_sha);
    REQUIRE(reported_bytes == payload.size());
    REQUIRE(std::filesystem::exists(verified->payload_path));
    std::filesystem::remove(verified->payload_path);

    // 2. Tampered payload must be REJECTED and deleted from staging
    const auto bad_rel = Updater::fetchLatestRelease(srv.url("/bad_latest"));
    REQUIRE(bad_rel.has_value());
    const auto rejected = Updater::downloadAndVerify(*bad_rel, InstallMode::Portable);
    REQUIRE_FALSE(rejected.has_value());
    REQUIRE(rejected.error().find("SHA-256") != std::string::npos);

    // 3. HTTP 404 & stop_token cancellation
    const auto missing = Updater::fetchLatestRelease(srv.url("/does_not_exist"));
    REQUIRE_FALSE(missing.has_value());
    REQUIRE(missing.error().find("404") != std::string::npos);

    std::stop_source cancel;
    cancel.request_stop();
    const auto cancelled = Updater::fetchLatestRelease(srv.url("/latest"), cancel.get_token());
    REQUIRE_FALSE(cancelled.has_value());
}

TEST_CASE("Updater installer command line and portable swap script relaunch AvsPrism post-update",
          "[engine][updater][relaunch]") {
    // 1. Installer mode passes /RELAUNCH=1 under /VERYSILENT (avoiding Restart Manager double-launch)
    const std::wstring cmd = Updater::buildInstallerCommandLine(
        L"C:\\Temp\\AvsPrism-0.2.0-windows-x64-setup.exe", L"C:\\Temp\\setup.log");
    REQUIRE(cmd.find(L"/VERYSILENT") != std::wstring::npos);
    REQUIRE(cmd.find(L"/SUPPRESSMSGBOXES") != std::wstring::npos);
    REQUIRE(cmd.find(L"/NORESTART") != std::wstring::npos);
    REQUIRE(cmd.find(L"/CLOSEAPPLICATIONS") != std::wstring::npos);
    REQUIRE(cmd.find(L"/RELAUNCH=1") != std::wstring::npos);
    REQUIRE(cmd.find(L"/RESTARTAPPLICATIONS") == std::wstring::npos);
    REQUIRE(cmd.find(L"/LOG=\"C:\\Temp\\setup.log\"") != std::wstring::npos);

    // 2. Live execution of Portable swap script: replaces files from ZIP and relaunches target
    std::error_code ec;
    const auto root = std::filesystem::temp_directory_path() / "avsprism_relaunch_test";
    std::filesystem::remove_all(root, ec);
    const auto payload_src = root / "src_payload";
    const auto dest_dir = root / "dest_app";
    std::filesystem::create_directories(payload_src);
    std::filesystem::create_directories(dest_dir);

    {
        std::ofstream f(dest_dir / "version.txt", std::ios::binary);
        f << "old_0.1.2";
    }
    {
        std::ofstream f(payload_src / "version.txt", std::ios::binary);
        f << "new_0.2.0";
    }
    const auto probe_cmd = payload_src / "relaunch_probe.cmd";
    {
        std::ofstream f(probe_cmd, std::ios::binary);
        f << "@echo RELAUNCHED_OK> \"%~dp0sentinel.txt\"\r\n";
    }

    const auto zip_path = root / "update.zip";
    const auto mk_zip_ps = root / "make_zip.ps1";
    {
        std::ofstream f(mk_zip_ps, std::ios::binary);
        f << "param([string]$Src, [string]$Zip)\n"
          << "Add-Type -AssemblyName System.IO.Compression.FileSystem\n"
          << "[System.IO.Compression.ZipFile]::CreateFromDirectory($Src, $Zip)\n";
    }
    auto runHiddenPs = [](std::wstring args) -> bool {
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        if (!CreateProcessW(nullptr, args.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                            nullptr, nullptr, &si, &pi)) {
            return false;
        }
        const DWORD w = WaitForSingleObject(pi.hProcess, 15000);
        DWORD code = 1;
        GetExitCodeProcess(pi.hProcess, &code);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return w == WAIT_OBJECT_0 && code == 0;
    };

    REQUIRE(runHiddenPs(std::format(
        L"powershell.exe -NoProfile -ExecutionPolicy Bypass -File \"{}\" -Src \"{}\" -Zip \"{}\"",
        mk_zip_ps.wstring(), payload_src.wstring(), zip_path.wstring())));
    REQUIRE(std::filesystem::exists(zip_path));

    const auto swap_ps = root / "apply_portable_update.ps1";
    {
        std::ofstream f(swap_ps, std::ios::binary);
        f << Updater::buildPortableUpdateScript();
    }
    const auto target_exe = dest_dir / "relaunch_probe.cmd";
    // Use an already-exited dummy PID (999999) so Wait-Process returns immediately
    REQUIRE(runHiddenPs(std::format(
        L"powershell.exe -NoProfile -ExecutionPolicy Bypass -File \"{}\" "
        L"-PidToWait 999999 -ZipPath \"{}\" -DestDir \"{}\" -ExePath \"{}\"",
        swap_ps.wstring(), zip_path.wstring(), dest_dir.wstring(), target_exe.wstring())));

    // Wait briefly for the relaunched probe to flush sentinel.txt
    const auto sentinel = dest_dir / "sentinel.txt";
    for (int i = 0; i < 60 && !std::filesystem::exists(sentinel); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    REQUIRE(std::filesystem::exists(sentinel));
    {
        std::ifstream in(dest_dir / "version.txt", std::ios::binary);
        std::ostringstream ss;
        ss << in.rdbuf();
        REQUIRE(ss.str() == "new_0.2.0");
    }
    REQUIRE_FALSE(std::filesystem::exists(zip_path));

    std::filesystem::remove_all(root, ec);
}
#endif
