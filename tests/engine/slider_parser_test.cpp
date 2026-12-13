#include "avs/AvsClip.h"
#include "avs/AvsEnvironment.h"
#include "avs/AvsLibrary.h"
#include "engine/FunctionDocs.h"
#include "engine/SliderParser.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>

using namespace avsprism::engine;

TEST_CASE("SliderParser parses integer, float, modulo, separator, and toggle/radio tags", "[slider]") {
    const std::string script =
        "[<separator=\"Color\">]\n"
        "ColorBarsHD(width=320, height=240)\n"
        "Tweak(hue=[<\"Hue\", -180.0, 180.0, 12.5 % 0.5>], sat=[<\"Sat\", 0.0, 3.0, 1.25+>])\n"
        "[<Sharpen=0>]\n"
        "Sharpen([<\"Amount\", 0, 100, 35 % 5>])\n"
        "[</Sharpen>]\n"
        "[<Resizer/Bicubic=1>]\n"
        "BicubicResize(640, 480)\n"
        "[</Resizer>]\n"
        "[<Resizer/Lanczos=0>]\n"
        "LanczosResize(640, 480)\n"
        "[</Resizer>]\n";

    const auto parsed = SliderParser::parse(script);
    REQUIRE(parsed.separators.size() == 1);
    REQUIRE(parsed.separators[0].title == "Color");

    REQUIRE(parsed.sliders.size() == 3);
    REQUIRE(parsed.sliders[0].label == "Hue");
    REQUIRE(parsed.sliders[0].group == "Color");
    REQUIRE(parsed.sliders[0].is_float);
    REQUIRE(parsed.sliders[0].current_value == Catch::Approx(12.5));
    REQUIRE(parsed.sliders[0].step == Catch::Approx(0.5));

    REQUIRE(parsed.sliders[1].label == "Sat");
    REQUIRE(parsed.sliders[1].rescale_mode == '+');
    REQUIRE(parsed.sliders[1].decimals == 2);

    REQUIRE(parsed.sliders[2].label == "Amount");
    REQUIRE_FALSE(parsed.sliders[2].is_float);
    REQUIRE(parsed.sliders[2].step == Catch::Approx(5.0));

    REQUIRE(parsed.toggles.size() == 3);
    REQUIRE(parsed.toggles[0].name == "Sharpen");
    REQUIRE_FALSE(parsed.toggles[0].enabled);
    REQUIRE(parsed.toggles[1].radio_group == "Resizer");
    REQUIRE(parsed.toggles[1].option_label == "Bicubic");
    REQUIRE(parsed.toggles[1].enabled);
    REQUIRE(parsed.toggles[2].radio_group == "Resizer");
    REQUIRE_FALSE(parsed.toggles[2].enabled);
}

TEST_CASE("SliderParser round-trip updates sliders, toggles, and radio groups cleanly", "[slider]") {
    const std::string script =
        "Tweak(hue=[<\"Hue\", -180.0, 180.0, 0.0 % 0.5>])\n"
        "[<Mode/A=1>]\nBlur(0.5)\n[</Mode>]\n"
        "[<Mode/B=0>]\nSharpen(0.5)\n[</Mode>]\n";

    const std::string updated = SliderParser::updateSliderValue(script, 0, 23.3);
    // 23.3 quantized to 0.5 step -> 23.5
    REQUIRE(updated.find("23.5 % 0.5>]") != std::string::npos);

    const std::string switched = SliderParser::setToggleEnabled(updated, 1, true);
    REQUIRE(switched.find("[<Mode/A=0>]") != std::string::npos);
    REQUIRE(switched.find("[<Mode/B=1>]") != std::string::npos);
}

TEST_CASE("SliderParser preprocesses tagged scripts for live AviSynth+ preserving line numbers",
          "[slider][avs]") {
    const std::string script =
        "[<separator=\"Main\">]\n"
        "ColorBarsHD(width=320, height=240)\n"
        "Tweak(hue=[<\"Hue\", -180.0, 180.0, 15.0>], sat=[<\"Sat\", 0.0, 3.0, 1.2>])\n"
        "[<DisabledBlock=0>]\n"
        "NonExistentPluginCallThatWouldFail()\n"
        "[</DisabledBlock>]\n"
        "BicubicResize([<\"Width\", 160, 640, 320 % 16>], 240)\n";

    const std::string clean = SliderParser::preprocessForAviSynth(script);
    REQUIRE(std::count(clean.begin(), clean.end(), '\n') ==
            std::count(script.begin(), script.end(), '\n'));
    REQUIRE(clean.find("[<") == std::string::npos);
    REQUIRE(clean.find("NonExistentPluginCallThatWouldFail") == std::string::npos);

    auto lib = avsprism::avs::AvsLibrary::load();
    if (!lib.has_value()) {
        SKIP("AviSynth+ runtime not present");
    }
    auto env = avsprism::avs::AvsEnvironment::create(*lib);
    REQUIRE(env.has_value());
    auto eval = (*env)->evalScript(clean);
    REQUIRE(eval.has_value());
    REQUIRE(eval->clip != nullptr);
    REQUIRE(eval->clip->info().width == 320);
}

TEST_CASE("SliderParser generates filter slider calls from FunctionDocs ranges", "[slider]") {
    FunctionDocs docs;
    docs.loadCoreDefaults();
    avsprism::avs::FunctionSignature sig;
    sig.name = "Tweak";
    sig.params = avsprism::avs::parseAvsParamString("c[hue]f[sat]f[bright]f[cont]f");

    const std::string call = SliderParser::generateSliderCall(sig, docs.find("Tweak"));
    REQUIRE(call.find("Tweak(hue=[<\"Tweak hue\", -180.00, 180.00, 0.00>]") != std::string::npos);
    REQUIRE(call.find("sat=[<\"Tweak sat\",") != std::string::npos);
}
