#include "engine/Updater.h"
#include "version.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

namespace {

std::string readTextFile(const std::filesystem::path& p) {
    std::ifstream in(p, std::ios::binary);
    REQUIRE(in.good());
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

std::vector<std::uint8_t> readBinaryFile(const std::filesystem::path& p) {
    std::ifstream in(p, std::ios::binary);
    REQUIRE(in.good());
    return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(in),
                                     std::istreambuf_iterator<char>());
}

}  // namespace

TEST_CASE("Release version, Inno Setup script, RTF license, and icon assets stay consistent",
          "[release][installer]") {
    const std::filesystem::path root(AVSPRISM_SOURCE_DIR);

    // 1. CMakeLists.txt PROJECT_VERSION matches src/version.h kVersionString
    const std::string cmake = readTextFile(root / "CMakeLists.txt");
    std::smatch m;
    REQUIRE(std::regex_search(cmake, m, std::regex(R"(VERSION\s+([0-9]+\.[0-9]+\.[0-9]+))")));
    REQUIRE(m[1].str() == std::string(avsprism::kVersionString));

    // 2. Inno Setup AppId matches kInstallerUninstallKey and asset naming matches Updater
    const std::string ver_rc = readTextFile(root / "cmake/version.rc.in");
    REQUIRE(ver_rc.find("VALUE \"FileDescription\",  \"AvsPrism\\0\"") != std::string::npos);

    const std::string iss = readTextFile(root / "installer/AvsPrism.iss.in");
    REQUIRE(iss.find("FriendlyAppName\"; ValueData: \"AvsPrism\"") != std::string::npos);
    REQUIRE(iss.find("Applications\\AvsPrism.exe\\SupportedTypes\"; ValueType: string; ValueName: \".mkv\"") !=
            std::string::npos);
    REQUIRE(iss.find("AppId={{8D4A6F1B-9C3E-4A2D-B7E5-3F1C9E2A6D44}") != std::string::npos);
    REQUIRE(avsprism::engine::kInstallerUninstallKey.find(
                "{8D4A6F1B-9C3E-4A2D-B7E5-3F1C9E2A6D44}_is1") != std::string_view::npos);
    REQUIRE(iss.find("OutputBaseFilename=AvsPrism-@PROJECT_VERSION@-windows-x64-setup") !=
            std::string::npos);
    REQUIRE(iss.find("LicenseFile=@CMAKE_SOURCE_DIR@\\installer\\LICENSE.rtf") !=
            std::string::npos);
    REQUIRE(iss.find("SetupIconFile=@CMAKE_SOURCE_DIR@\\src\\ui\\icons\\avsprism.ico") !=
            std::string::npos);
    REQUIRE(iss.find("Check: ShouldRelaunchAfterUpdate") != std::string::npos);
    REQUIRE(iss.find("{param:RELAUNCH|0}") != std::string::npos);
    REQUIRE(iss.find("/RESTARTAPPLICATIONS") != std::string::npos);
    // Ensure [Code] section contains no INI ';' comment lines (Pascal requires '//')
    const auto code_pos = iss.find("[Code]");
    REQUIRE(code_pos != std::string::npos);
    REQUIRE(iss.find("\n;", code_pos) == std::string::npos);

    // 3. Installer LICENSE.rtf is valid, balanced RTF containing complete GPLv3 sections
    const std::string rtf = readTextFile(root / "installer/LICENSE.rtf");
    REQUIRE(rtf.starts_with("{\\rtf1"));
    int depth = 0;
    bool balanced = true;
    for (std::size_t i = 0; i < rtf.size(); ++i) {
        if (rtf[i] == '\\' && i + 1 < rtf.size() && (rtf[i + 1] == '{' || rtf[i + 1] == '}')) {
            ++i;
            continue;
        }
        if (rtf[i] == '{') ++depth;
        if (rtf[i] == '}') --depth;
        if (depth < 0) balanced = false;
    }
    REQUIRE(balanced);
    REQUIRE(depth == 0);
    REQUIRE(rtf.find("GNU GENERAL PUBLIC LICENSE") != std::string::npos);
    REQUIRE(rtf.find("Version 3, 29 June 2007") != std::string::npos);
    REQUIRE(rtf.find("0. Definitions.") != std::string::npos);
    REQUIRE(rtf.find("17. Interpretation of Sections 15 and 16.") != std::string::npos);

    // 4. Multi-resolution Windows .ico contains valid 16..256 PNG payloads
    const auto ico = readBinaryFile(root / "src/ui/icons/avsprism.ico");
    REQUIRE(ico.size() > 6 + 7 * 16);
    const std::uint16_t ico_type = static_cast<std::uint16_t>(ico[2] | (ico[3] << 8));
    const std::uint16_t ico_count = static_cast<std::uint16_t>(ico[4] | (ico[5] << 8));
    REQUIRE(ico_type == 1);
    REQUIRE(ico_count == 7);
    const std::uint8_t png_magic[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    for (std::uint16_t i = 0; i < ico_count; ++i) {
        const std::size_t entry = 6 + static_cast<std::size_t>(i) * 16;
        const std::uint32_t offset =
            static_cast<std::uint32_t>(ico[entry + 12]) |
            (static_cast<std::uint32_t>(ico[entry + 13]) << 8) |
            (static_cast<std::uint32_t>(ico[entry + 14]) << 16) |
            (static_cast<std::uint32_t>(ico[entry + 15]) << 24);
        REQUIRE(offset + 8 <= ico.size());
        REQUIRE(std::equal(std::begin(png_magic), std::end(png_magic), ico.begin() + offset));
    }

    // 5. Required Qt UI icon assets exist
    for (const char* icon : {"avsprism.png", "check_dark.svg", "check_light.svg",
                             "radio_dark.svg", "radio_light.svg", "chevron_down_dark.svg",
                             "chevron_up_dark.svg", "chevron_down_light.svg",
                             "chevron_up_light.svg"}) {
        REQUIRE(std::filesystem::exists(root / "src/ui/icons" / icon));
    }

    // 6. Release packager deploys AvsPrismWorker.exe alongside AvsPrism.exe
    const std::string pkg_script = readTextFile(root / "scripts/package_release.ps1");
    REQUIRE(pkg_script.find("AvsPrismWorker.exe") != std::string::npos);

    // 7. Release notes provide concise highlights for the current version + full changelog link,
    //    and the GitHub Actions release workflow publishes RELEASE_NOTES.md on tagged releases.
    const std::string notes = readTextFile(root / "RELEASE_NOTES.md");
    REQUIRE(notes.find("## Highlights") != std::string::npos);
    REQUIRE(notes.find("v" + std::string(avsprism::kVersionString)) != std::string::npos);
    REQUIRE(notes.find("full changelog") != std::string::npos);
    REQUIRE(notes.find("/compare/") != std::string::npos);

    const std::string workflow = readTextFile(root / ".github/workflows/build.yml");
    REQUIRE(workflow.find("body_path: RELEASE_NOTES.md") != std::string::npos);
    REQUIRE(workflow.find("generate_release_notes: false") != std::string::npos);

    // 8. VS Code C++23 IntelliSense & clean compile_commands.json sync stay intact
    REQUIRE(cmake.find("CMAKE_EXPORT_COMPILE_COMMANDS ON") != std::string::npos);
    REQUIRE(cmake.find("CMAKE_CXX_SCAN_FOR_MODULES OFF") != std::string::npos);

    const std::string cpp_props = readTextFile(root / ".vscode/c_cpp_properties.json");
    REQUIRE(cpp_props.find("\"c++23\"") != std::string::npos);
    REQUIRE(cpp_props.find("compile_commands.json") != std::string::npos);

    const std::string vscode_settings = readTextFile(root / ".vscode/settings.json");
    REQUIRE(vscode_settings.find("\"c++23\"") != std::string::npos);
    REQUIRE(vscode_settings.find("compile_commands.json") != std::string::npos);
    REQUIRE(vscode_settings.find("\"*.h\": \"cpp\"") != std::string::npos);

    REQUIRE(std::filesystem::exists(root / ".vscode/tasks.json"));
    REQUIRE(std::filesystem::exists(root / ".vscode/launch.json"));
    REQUIRE(std::filesystem::exists(root / ".clangd"));
}
