#pragma once

#include <compare>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace avsprism::engine {

inline constexpr std::string_view kUpdateDefaultApiUrl =
    "https://api.github.com/repos/Giorgi-Apriashvili/AvsPrism/releases/latest";
inline constexpr std::string_view kUpdateRepoUrl =
    "https://github.com/Giorgi-Apriashvili/AvsPrism";
inline constexpr std::string_view kUpdateReleasesUrl =
    "https://github.com/Giorgi-Apriashvili/AvsPrism/releases";
inline constexpr std::string_view kUpdateSumsAssetName = "SHA256SUMS.txt";
inline constexpr std::string_view kInstallerUninstallKey =
    "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\"
    "{8D4A6F1B-9C3E-4A2D-B7E5-3F1C9E2A6D44}_is1";

struct SemVer {
    int major = 0;
    int minor = 0;
    int patch = 0;
    auto operator<=>(const SemVer&) const = default;
};

enum class InstallMode : std::uint8_t {
    Installer = 0,
    Portable,
};

struct ReleaseAsset {
    std::string name;
    std::string download_url;
    std::string api_url;
    std::uint64_t size_bytes = 0;
};

struct ReleaseInfo {
    std::string tag;
    SemVer version;
    std::string html_url;
    std::string body;
    std::vector<ReleaseAsset> assets;
};

struct VerifiedUpdate {
    std::filesystem::path payload_path;
    std::string sha256_hex;
    ReleaseInfo release;
    InstallMode mode = InstallMode::Portable;
};

using DownloadProgressFn = std::function<void(std::uint64_t downloaded, std::uint64_t total)>;

class Updater final {
public:
    [[nodiscard]] static std::optional<SemVer> parseVersion(std::string_view text);
    [[nodiscard]] static std::string formatVersion(const SemVer& v);
    [[nodiscard]] static bool isTrustedReleaseUrl(std::string_view url);
    [[nodiscard]] static std::string releaseNotesUrl(std::string_view html_url);
    [[nodiscard]] static std::string assetName(const SemVer& v, InstallMode mode);
    [[nodiscard]] static const ReleaseAsset* findAsset(const ReleaseInfo& release,
                                                       std::string_view name);
    [[nodiscard]] static std::optional<std::string> findSha256(std::string_view sums_text,
                                                               std::string_view file_name);
    [[nodiscard]] static std::expected<ReleaseInfo, std::string> parseReleaseJson(
        std::string_view json_text);
    [[nodiscard]] static std::expected<std::string, std::string> computeFileSha256(
        const std::filesystem::path& file_path);
    [[nodiscard]] static InstallMode detectInstallMode();
    [[nodiscard]] static std::string effectiveApiUrl();

    [[nodiscard]] static std::expected<ReleaseInfo, std::string> fetchLatestRelease(
        std::string_view api_url = {}, std::stop_token stop = {});
    [[nodiscard]] static std::expected<VerifiedUpdate, std::string> downloadAndVerify(
        const ReleaseInfo& release, InstallMode mode, const DownloadProgressFn& on_progress = {},
        std::stop_token stop = {});
    [[nodiscard]] static std::expected<void, std::string> launchVerifiedUpdate(
        const VerifiedUpdate& update);
    [[nodiscard]] static std::wstring buildInstallerCommandLine(
        const std::filesystem::path& installer_path, const std::filesystem::path& log_path);
    [[nodiscard]] static std::string buildPortableUpdateScript();
};

}  // namespace avsprism::engine
