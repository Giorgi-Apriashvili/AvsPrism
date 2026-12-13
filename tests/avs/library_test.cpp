#include "avs/AvsLibrary.h"
#include "avs/AvsSehGuard.h"

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <thread>
#include <vector>

using namespace avsprism::avs;

TEST_CASE("AvsSehGuard captures hardware access violations cleanly", "[avs][seh]") {
    auto ok = sehInvoke([]() -> int { return 123; });
    REQUIRE(ok.has_value());
    REQUIRE(*ok == 123);

    auto fault = sehInvoke([]() -> int {
        volatile int* null_ptr = nullptr;
        return *null_ptr;
    });
    REQUIRE_FALSE(fault.has_value());
    REQUIRE(fault.error().find("EXCEPTION_ACCESS_VIOLATION") != std::string::npos);
}

TEST_CASE("AvsLibrary fails gracefully on missing DLL path", "[avs][library]") {
    const auto missing = AvsLibrary::load("C:/nonexistent/definitely_missing_avisynth.dll");
    REQUIRE_FALSE(missing.has_value());
    REQUIRE(missing.error().find("Failed to load") != std::string::npos);
}

TEST_CASE("AvsLibrary loads live AviSynth+ and detects v14 capabilities", "[avs][library]") {
    const auto loaded = AvsLibrary::load();
    REQUIRE(loaded.has_value());

    const auto& lib = *loaded;
    const auto& caps = lib->capabilities();
    REQUIRE(caps.interface_version >= 11);
    REQUIRE(caps.has_v9);
    REQUIRE(caps.has_v11);
    REQUIRE(caps.has_64bit_values);
    REQUIRE_FALSE(caps.loaded_path.empty());
    REQUIRE_FALSE(caps.version_banner.empty());
    REQUIRE(caps.version_banner.find("AviSynth") != std::string::npos);
}

TEST_CASE("AvsLibrary creates and destroys multiple environments concurrently", "[avs][library]") {
    const auto loaded = AvsLibrary::load();
    REQUIRE(loaded.has_value());
    const auto& lib = *loaded;

    std::vector<std::jthread> workers;
    std::atomic<int> successes{0};
    for (int i = 0; i < 4; ++i) {
        workers.emplace_back([&lib, &successes]() {
            auto env = lib->createRawEnvironment();
            if (env.has_value() && *env != nullptr) {
                ++successes;
                lib->destroyRawEnvironment(*env);
            }
        });
    }
    workers.clear();
    REQUIRE(successes.load() == 4);
}
