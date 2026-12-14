#include "engine/Updater.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>

using namespace avsprism::engine;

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

    REQUIRE(Updater::assetName(*v1, InstallMode::Installer) ==
            "AvsPrism-0.2.0-windows-x64-setup.exe");
    REQUIRE(Updater::assetName(*v1, InstallMode::Portable) ==
            "AvsPrism-0.2.0-windows-x64.zip");

    REQUIRE(Updater::isTrustedReleaseUrl(
        "https://github.com/Giorgi-Apriashvili/AvsPrism/releases/tag/v0.2.0"));
    REQUIRE_FALSE(Updater::isTrustedReleaseUrl("https://evil.example.com/releases/tag/v0.2.0"));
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

    const std::string sums =
        "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef  "
        "AvsPrism-1.2.3-windows-x64-setup.exe\r\n"
        "fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210 *AvsPrism-1.2.3-windows-x64.zip\n";
    REQUIRE(Updater::findSha256(sums, "AvsPrism-1.2.3-windows-x64-setup.exe") ==
            "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef");
    REQUIRE(Updater::findSha256(sums, "AvsPrism-1.2.3-windows-x64.zip") ==
            "fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210");
    REQUIRE_FALSE(Updater::findSha256(sums, "missing.exe").has_value());

    // Windows CNG BCrypt SHA-256 verification against known NIST test vector ("abc")
    const auto tmp = std::filesystem::temp_directory_path() / "avsprism_sha256_test.bin";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        f.write("abc", 3);
    }
    const auto digest = Updater::computeFileSha256(tmp);
    std::filesystem::remove(tmp);
    REQUIRE(digest.has_value());
    REQUIRE(*digest == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
}
