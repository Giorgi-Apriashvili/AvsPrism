#include "engine/FunctionDocs.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using namespace avsprism::engine;

TEST_CASE("FunctionDocs loads core filter ranges and imports AvsPmod definitions",
          "[engine][docs]") {
    FunctionDocs docs;
    docs.loadCoreDefaults();

    const auto* tweak = docs.find("tweak");
    REQUIRE(tweak != nullptr);
    const auto* hue = docs.findParam("Tweak", "hue");
    REQUIRE(hue != nullptr);
    REQUIRE(hue->default_value == "0.0");
    REQUIRE(hue->min_value.value() == Catch::Approx(-180.0));
    REQUIRE(hue->max_value.value() == Catch::Approx(180.0));

    const char* avspmod_export = R"(
        # AvsPmod custom plugin presets
        KNLMeansCL(clip, int "d"=0 (0 to 16), int "a"=2 (0 to 8), float "h"=1.2 (0.0 to 10.0))
        CAS(clip, float "sharpness"=0.5 (0.0 to 1.0))
    )";
    REQUIRE(docs.importAvsPmodText(avspmod_export) == 2);

    const auto* h_param = docs.findParam("KNLMeansCL", "h");
    REQUIRE(h_param != nullptr);
    REQUIRE(h_param->default_value == "1.2");
    REQUIRE(h_param->min_value.value() == Catch::Approx(0.0));
    REQUIRE(h_param->max_value.value() == Catch::Approx(10.0));

    const auto* sharp = docs.findParam("CAS", "sharpness");
    REQUIRE(sharp != nullptr);
    REQUIRE(sharp->max_value.value() == Catch::Approx(1.0));
}
