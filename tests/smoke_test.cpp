#include "version.h"

#include <avisynth_c_loader.h>

#include <catch2/catch_test_macros.hpp>

#include <expected>
#include <format>
#include <string>

TEST_CASE("AvsPrism version metadata is defined", "[smoke]") {
    REQUIRE(avsprism::kAppName == "AvsPrism");
    REQUIRE(avsprism::kVersionMajor >= 0);
    REQUIRE(avsprism::kVersionMinor >= 0);
    REQUIRE(avsprism::kVersionPatch >= 0);
    REQUIRE(avsprism::kVersionString ==
            std::format("{}.{}.{}", avsprism::kVersionMajor, avsprism::kVersionMinor,
                        avsprism::kVersionPatch));
}

TEST_CASE("C++23 std::expected works cleanly", "[smoke]") {
    auto parse_positive = [](int v) -> std::expected<int, std::string> {
        if (v <= 0) {
            return std::unexpected("value must be positive");
        }
        return v;
    };

    const auto ok = parse_positive(42);
    REQUIRE(ok.has_value());
    REQUIRE(*ok == 42);

    const auto err = parse_positive(-1);
    REQUIRE_FALSE(err.has_value());
    REQUIRE(err.error() == "value must be positive");
}

TEST_CASE("AviSynth+ v14 C loader header compiles and declares expected interface", "[smoke][avs]") {
    STATIC_REQUIRE(AVISYNTH_INTERFACE_VERSION >= 14);

    AVS_Library* lib = avs_load_library(nullptr);
    if (lib != nullptr) {
        AVS_ScriptEnvironment* env = avs_library_create_script_environment(lib);
        REQUIRE(env != nullptr);
        REQUIRE(lib->interface_version >= 6);
        lib->avs_delete_script_environment(env);
        avs_free_library(lib);
    }
}
