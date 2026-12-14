#include "engine/Updater.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <format>
#include <fstream>

#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#endif

namespace avsprism::engine {

namespace {

bool isHexChar(char c) noexcept {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

std::string toLowerAscii(std::string_view s) {
    std::string out(s.size(), '\0');
    std::transform(s.begin(), s.end(), out.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return out;
}

std::string normalizeWinDir(std::string_view s) {
    std::string out = toLowerAscii(s);
    std::replace(out.begin(), out.end(), '/', '\\');
    while (out.size() > 3 && out.back() == '\\') {
        out.pop_back();
    }
    return out;
}

bool readJsonString(std::string_view js, std::size_t& pos, std::string& out) {
    if (pos >= js.size() || js[pos] != '"') return false;
    ++pos;
    out.clear();
    while (pos < js.size()) {
        const char ch = js[pos++];
        if (ch == '"') return true;
        if (ch == '\\' && pos < js.size()) {
            const char esc = js[pos++];
            switch (esc) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u':
                    if (pos + 4 <= js.size()) {
                        pos += 4;
                        out.push_back('?');
                    }
                    break;
                default: out.push_back(esc); break;
            }
        } else {
            out.push_back(ch);
        }
    }
    return false;
}

void skipWs(std::string_view js, std::size_t& pos) {
    while (pos < js.size() && (js[pos] == ' ' || js[pos] == '\t' || js[pos] == '\r' ||
                               js[pos] == '\n')) {
        ++pos;
    }
}

void skipJsonValue(std::string_view js, std::size_t& pos) {
    skipWs(js, pos);
    if (pos >= js.size()) return;
    if (js[pos] == '"') {
        std::string tmp;
        (void)readJsonString(js, pos, tmp);
        return;
    }
    if (js[pos] == '{' || js[pos] == '[') {
        const char open = js[pos++];
        const char close = (open == '{') ? '}' : ']';
        int depth = 1;
        while (pos < js.size() && depth > 0) {
            if (js[pos] == '"') {
                std::string tmp;
                (void)readJsonString(js, pos, tmp);
            } else {
                if (js[pos] == open) ++depth;
                else if (js[pos] == close) --depth;
                ++pos;
            }
        }
        return;
    }
    while (pos < js.size() && js[pos] != ',' && js[pos] != '}' && js[pos] != ']' &&
           !std::isspace(static_cast<unsigned char>(js[pos]))) {
        ++pos;
    }
}

bool parseAssetObject(std::string_view js, std::size_t& pos, ReleaseAsset& out) {
    skipWs(js, pos);
    if (pos >= js.size() || js[pos] != '{') return false;
    ++pos;
    while (pos < js.size()) {
        skipWs(js, pos);
        if (pos < js.size() && js[pos] == '}') {
            ++pos;
            return true;
        }
        std::string key;
        if (!readJsonString(js, pos, key)) return false;
        skipWs(js, pos);
        if (pos >= js.size() || js[pos] != ':') return false;
        ++pos;
        skipWs(js, pos);
        if (key == "name" && pos < js.size() && js[pos] == '"') {
            (void)readJsonString(js, pos, out.name);
        } else if (key == "browser_download_url" && pos < js.size() && js[pos] == '"') {
            (void)readJsonString(js, pos, out.download_url);
        } else if (key == "url" && pos < js.size() && js[pos] == '"') {
            (void)readJsonString(js, pos, out.api_url);
        } else if (key == "size" && pos < js.size() && std::isdigit(static_cast<unsigned char>(js[pos]))) {
            const std::size_t start = pos;
            while (pos < js.size() && std::isdigit(static_cast<unsigned char>(js[pos]))) ++pos;
            (void)std::from_chars(js.data() + start, js.data() + pos, out.size_bytes);
        } else {
            skipJsonValue(js, pos);
        }
        skipWs(js, pos);
        if (pos < js.size() && js[pos] == ',') ++pos;
    }
    return false;
}

#ifdef _WIN32
std::wstring utf8ToWide(std::string_view s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(static_cast<std::size_t>(std::max(0, n)), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}
#endif

}  // namespace

std::optional<SemVer> Updater::parseVersion(std::string_view text) {
    if (!text.empty() && (text.front() == 'v' || text.front() == 'V')) text.remove_prefix(1);
    const auto d1 = text.find('.');
    if (d1 == std::string_view::npos) return std::nullopt;
    const auto d2 = text.find('.', d1 + 1);
    if (d2 == std::string_view::npos || text.find('.', d2 + 1) != std::string_view::npos) {
        return std::nullopt;
    }
    SemVer v;
    auto parsePart = [](std::string_view part, int& out) -> bool {
        if (part.empty()) return false;
        for (char c : part) {
            if (!std::isdigit(static_cast<unsigned char>(c))) return false;
        }
        const auto [p, ec] = std::from_chars(part.data(), part.data() + part.size(), out);
        return ec == std::errc{} && p == part.data() + part.size() && out >= 0;
    };
    if (!parsePart(text.substr(0, d1), v.major) ||
        !parsePart(text.substr(d1 + 1, d2 - d1 - 1), v.minor) ||
        !parsePart(text.substr(d2 + 1), v.patch)) {
        return std::nullopt;
    }
    return v;
}

std::string Updater::formatVersion(const SemVer& v) {
    return std::format("{}.{}.{}", v.major, v.minor, v.patch);
}

bool Updater::isTrustedReleaseUrl(std::string_view url) {
    return url.starts_with(kUpdateReleasesUrl) &&
           url.find_first_of(" \t\r\n\"'<>") == std::string_view::npos;
}

std::string Updater::releaseNotesUrl(std::string_view html_url) {
    return isTrustedReleaseUrl(html_url) ? std::string(html_url) : std::string(kUpdateReleasesUrl);
}

std::string Updater::assetName(const SemVer& v, InstallMode mode) {
    return (mode == InstallMode::Installer)
               ? std::format("AvsPrism-{}-windows-x64-setup.exe", formatVersion(v))
               : std::format("AvsPrism-{}-windows-x64.zip", formatVersion(v));
}

const ReleaseAsset* Updater::findAsset(const ReleaseInfo& release, std::string_view name) {
    for (const auto& a : release.assets) {
        if (a.name == name) return &a;
    }
    return nullptr;
}

std::optional<std::string> Updater::findSha256(std::string_view sums_text,
                                               std::string_view file_name) {
    std::size_t pos = 0;
    while (pos < sums_text.size()) {
        std::size_t nl = sums_text.find('\n', pos);
        if (nl == std::string_view::npos) nl = sums_text.size();
        std::string_view line = sums_text.substr(pos, nl - pos);
        pos = (nl < sums_text.size()) ? nl + 1 : sums_text.size();
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (line.size() < 66) continue;

        bool hex_ok = true;
        for (std::size_t i = 0; i < 64; ++i) {
            if (!isHexChar(line[i])) {
                hex_ok = false;
                break;
            }
        }
        if (!hex_ok || line[64] != ' ' || (line[65] != ' ' && line[65] != '*')) continue;
        if (line.substr(66) == file_name) return toLowerAscii(line.substr(0, 64));
    }
    return std::nullopt;
}

std::expected<ReleaseInfo, std::string> Updater::parseReleaseJson(std::string_view js) {
    std::size_t pos = 0;
    skipWs(js, pos);
    if (pos >= js.size() || js[pos] != '{') return std::unexpected("Invalid GitHub release JSON");
    ++pos;

    ReleaseInfo info;
    while (pos < js.size()) {
        skipWs(js, pos);
        if (pos < js.size() && js[pos] == '}') break;
        std::string key;
        if (!readJsonString(js, pos, key)) return std::unexpected("Malformed release JSON key");
        skipWs(js, pos);
        if (pos >= js.size() || js[pos] != ':') return std::unexpected("Malformed JSON separator");
        ++pos;
        skipWs(js, pos);
        if (key == "tag_name" && pos < js.size() && js[pos] == '"') {
            (void)readJsonString(js, pos, info.tag);
        } else if (key == "html_url" && pos < js.size() && js[pos] == '"') {
            std::string url;
            if (readJsonString(js, pos, url) && isTrustedReleaseUrl(url)) info.html_url = std::move(url);
        } else if (key == "body" && pos < js.size() && js[pos] == '"') {
            (void)readJsonString(js, pos, info.body);
        } else if (key == "assets" && pos < js.size() && js[pos] == '[') {
            ++pos;
            while (pos < js.size()) {
                skipWs(js, pos);
                if (pos < js.size() && js[pos] == ']') {
                    ++pos;
                    break;
                }
                ReleaseAsset asset;
                if (!parseAssetObject(js, pos, asset)) {
                    return std::unexpected("Malformed asset entry in release JSON");
                }
                if (!asset.name.empty()) info.assets.push_back(std::move(asset));
                skipWs(js, pos);
                if (pos < js.size() && js[pos] == ',') ++pos;
            }
        } else {
            skipJsonValue(js, pos);
        }
        skipWs(js, pos);
        if (pos < js.size() && js[pos] == ',') ++pos;
    }

    auto ver = parseVersion(info.tag);
    if (!ver.has_value()) {
        return std::unexpected(std::format("Unsupported release version tag '{}'", info.tag));
    }
    info.version = *ver;
    return info;
}

std::expected<std::string, std::string> Updater::computeFileSha256(
    const std::filesystem::path& file_path) {
#ifdef _WIN32
    std::ifstream in(file_path, std::ios::binary);
    if (!in) return std::unexpected("Failed to open file for SHA-256 verification");
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) {
        return std::unexpected("BCryptOpenAlgorithmProvider(SHA256) failed");
    }
    if (BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) != 0) {
        BCryptCloseAlgorithmProvider(alg, 0);
        return std::unexpected("BCryptCreateHash failed");
    }
    std::array<unsigned char, 65536> buf{};
    while (in) {
        in.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
        const auto got = static_cast<ULONG>(in.gcount());
        if (got > 0) (void)BCryptHashData(hash, buf.data(), got, 0);
    }
    std::array<unsigned char, 32> digest{};
    const NTSTATUS st = BCryptFinishHash(hash, digest.data(), static_cast<ULONG>(digest.size()), 0);
    BCryptDestroyHash(hash);
    BCryptCloseAlgorithmProvider(alg, 0);
    if (st != 0) return std::unexpected("BCryptFinishHash failed");
    static constexpr char kHex[] = "0123456789abcdef";
    std::string hex;
    hex.reserve(64);
    for (unsigned char b : digest) {
        hex.push_back(kHex[b >> 4]);
        hex.push_back(kHex[b & 0x0F]);
    }
    return hex;
#else
    (void)file_path;
    return std::unexpected("SHA-256 verification requires Windows CNG");
#endif
}

InstallMode Updater::detectInstallMode() {
#ifdef _WIN32
    wchar_t exe_buf[MAX_PATH]{};
    const DWORD exe_n = GetModuleFileNameW(nullptr, exe_buf, MAX_PATH);
    if (exe_n == 0 || exe_n >= MAX_PATH) return InstallMode::Portable;
    const auto exe_dir = std::filesystem::path(exe_buf).parent_path().u8string();
    const std::string cur_dir =
        normalizeWinDir(std::string_view(reinterpret_cast<const char*>(exe_dir.data()), exe_dir.size()));

    HKEY hk = nullptr;
    const std::wstring key_w = utf8ToWide(kInstallerUninstallKey);
    if (RegOpenKeyExW(HKEY_CURRENT_USER, key_w.c_str(), 0, KEY_READ, &hk) == ERROR_SUCCESS) {
        wchar_t loc[MAX_PATH]{};
        DWORD sz = sizeof(loc);
        const LSTATUS q = RegQueryValueExW(hk, L"InstallLocation", nullptr, nullptr,
                                           reinterpret_cast<LPBYTE>(loc), &sz);
        RegCloseKey(hk);
        if (q == ERROR_SUCCESS && loc[0] != L'\0') {
            const auto loc_u8 = std::filesystem::path(loc).u8string();
            const std::string inst_dir = normalizeWinDir(
                std::string_view(reinterpret_cast<const char*>(loc_u8.data()), loc_u8.size()));
            if (cur_dir == inst_dir) return InstallMode::Installer;
        }
    }
#endif
    return InstallMode::Portable;
}

std::string Updater::effectiveApiUrl() {
#ifdef _WIN32
    wchar_t buf[512]{};
    const DWORD n = GetEnvironmentVariableW(L"AVSPRISM_UPDATE_API", buf, 512);
    if (n > 0 && n < 512) {
        const auto u8 = std::filesystem::path(buf).u8string();
        return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
    }
#endif
    return std::string(kUpdateDefaultApiUrl);
}

}  // namespace avsprism::engine
