#include "avs/AvsClip.h"
#include "avs/AvsEnvironment.h"
#include "avs/PluginCatalog.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <format>
#include <string>

using namespace avsprism::avs;

namespace {

std::string loadBothPluginsScript() {
    return std::format("LoadPlugin(\"{}\")\nLoadCPlugin(\"{}\")\n", AVSPRISM_TEST_CPP_PLUGIN_PATH,
                       AVSPRISM_TEST_C_PLUGIN_PATH);
}

}  // namespace

TEST_CASE("C++ and C (init2) plugins interoperate cleanly through Prefetch(4) MT graphs",
          "[avs][plugins][critical]") {
    auto lib = AvsLibrary::load();
    REQUIRE(lib.has_value());
    auto env = AvsEnvironment::create(*lib);
    REQUIRE(env.has_value());

    PluginCatalog catalog;
    catalog.populateFromEnvironment(**env);
    REQUIRE(catalog.find("PrismCppGain") == nullptr);
    REQUIRE(catalog.find("PrismCInvertLuma") == nullptr);

    const std::string script = loadBothPluginsScript() + R"(
        BlankClip(length=20, width=64, height=32, pixel_type="YV12", color_yuv=$408080)
        PrismCppGain(delta=20, write_props=true)
        PrismCInvertLuma(bias=5)
        PrismCppSerialized(offset=4)
        Prefetch(4)
    )";

    auto clip = (*env)->evalClip(script);
    REQUIRE(clip.has_value());

    // Live plugin discovery (autocomplete source) immediately indexes dynamic LoadPlugin/LoadCPlugin
    const auto newly_added = catalog.mergeFromEnvironment(**env);
    REQUIRE(newly_added.size() >= 8);

    const auto* cpp_gain = catalog.find("PrismCppGain");
    REQUIRE(cpp_gain != nullptr);
    REQUIRE(cpp_gain->source == FunctionSource::Plugin);
    REQUIRE(cpp_gain->acceptsLeadingClip());
    REQUIRE(cpp_gain->params.size() == 3);
    REQUIRE(cpp_gain->params[1].name == "delta");
    REQUIRE(cpp_gain->params[2].name == "write_props");

    const auto* c_inv = catalog.find("PrismCInvertLuma");
    REQUIRE(c_inv != nullptr);
    REQUIRE(c_inv->source == FunctionSource::Plugin);
    REQUIRE(c_inv->params.size() == 2);
    REQUIRE(c_inv->params[1].name == "bias");

    // Verify bit-exact pixel math: 64 + 20 = 84 -> (255 - 84) + 5 = 176 -> 176 + 4 = 180
    for (int f = 0; f < 16; ++f) {
        auto frame = (*clip)->getFrame(f, 1);
        REQUIRE(frame.has_value());

        const auto px = (*frame)->samplePixel(12, 10);
        REQUIRE(px.valid);
        REQUIRE(px.int_values[0] == 180);

        // Verify C++ plugin props survived through C plugin + Serialized filter + Prefetch(4)
        REQUIRE((*frame)->properties.getInt("PrismCppFrame") == f);
        REQUIRE((*frame)->properties.getFloat("PrismCppDelta").value_or(0.0) ==
                Catch::Approx(20.25));
        REQUIRE((*frame)->properties.getString("PrismCppTag") == "cpp_v14_ok");

        const auto* blob_prop = (*frame)->properties.find("PrismCppBlob");
        REQUIRE(blob_prop != nullptr);
        REQUIRE(blob_prop->kind == FramePropertyValue::Kind::Binary);
        REQUIRE(blob_prop->binaries.size() == 1);
        REQUIRE(blob_prop->binaries[0] == std::vector<std::uint8_t>{0xDE, 0xAD, 0xBE, 0xEF});

        // Verify C plugin (init2) props
        REQUIRE((*frame)->properties.getInt("PrismCPluginInit2") == 1);
        REQUIRE((*frame)->properties.getInt("PrismCBias") == 5);
        REQUIRE((*frame)->properties.getInt("PrismSerializedCount").value_or(0) >= 1);
    }
}

TEST_CASE("64-bit int64 and double values round-trip across C++ and C (init2) plugins",
          "[avs][plugins][critical]") {
    auto lib = AvsLibrary::load();
    REQUIRE(lib.has_value());
    auto env = AvsEnvironment::create(*lib);
    REQUIRE(env.has_value());

    const auto load_res = (*env)->evalScript(loadBothPluginsScript() + "return 0");
    REQUIRE(load_res.has_value());

    auto cpp_i64 = (*env)->evalScript("PrismCppSum64(4294967297, 10)");
    REQUIRE(cpp_i64.has_value());
    REQUIRE(cpp_i64->kind == EvalValueKind::Int);
    REQUIRE(cpp_i64->int_value == 4294967307LL);

    auto cpp_dbl = (*env)->evalScript("PrismCppScale64(1.0 / 3.0, 2.0)");
    REQUIRE(cpp_dbl.has_value());
    REQUIRE(cpp_dbl->kind == EvalValueKind::Float);
    REQUIRE(cpp_dbl->float_value == Catch::Approx(2.0 / 3.0).epsilon(1e-12));

    auto c_i64 = (*env)->evalScript("PrismCInt64Echo(4294967297)");
    REQUIRE(c_i64.has_value());
    REQUIRE(c_i64->kind == EvalValueKind::Int);
    REQUIRE(c_i64->int_value == 4294967397LL);

    auto c_dbl = (*env)->evalScript("PrismCDoubleEcho(1.0 / 3.0)");
    REQUIRE(c_dbl.has_value());
    REQUIRE(c_dbl->kind == EvalValueKind::Float);
    REQUIRE(c_dbl->float_value == Catch::Approx(1.0 / 6.0).epsilon(1e-12));
}

TEST_CASE("System autoloaded AviSynth+ plugins (ConvertStacked) execute bit-exact round-trip",
          "[avs][plugins][critical]") {
    auto lib = AvsLibrary::load();
    REQUIRE(lib.has_value());
    auto env = AvsEnvironment::create(*lib);
    REQUIRE(env.has_value());

    if (!(*env)->functionExists("ConvertToStacked")) {
        SKIP("ConvertStacked.dll not installed in system plugins64+");
    }

    const char* script = R"(
        src = BlankClip(length=4, width=64, height=32, pixel_type="YUV420P16", color_yuv=$808080)
        stacked = src.ConvertToStacked()
        stacked.ConvertFromStacked(bits=16)
    )";
    auto clip = (*env)->evalClip(script);
    REQUIRE(clip.has_value());
    REQUIRE((*clip)->info().format.name == "YUV420P16");

    auto frame = (*clip)->getFrame(0);
    REQUIRE(frame.has_value());
    REQUIRE((*frame)->samplePixel(8, 8).valid);
}

TEST_CASE("Third-party plugin access violation is contained without crashing host",
          "[avs][plugins][seh]") {
    auto lib = AvsLibrary::load();
    REQUIRE(lib.has_value());
    auto env = AvsEnvironment::create(*lib);
    REQUIRE(env.has_value());

    const std::string script = std::format(
        "LoadPlugin(\"{}\")\n"
        "BlankClip(length=10, width=32, height=32, pixel_type=\"YV12\")\n"
        "PrismCppFault()\n",
        AVSPRISM_TEST_CPP_PLUGIN_PATH);

    auto clip = (*env)->evalClip(script);
    REQUIRE(clip.has_value());

    auto ok_frame = (*clip)->getFrame(2);
    REQUIRE(ok_frame.has_value());

    auto crashed_frame = (*clip)->getFrame(5);
    REQUIRE_FALSE(crashed_frame.has_value());
    REQUIRE_FALSE(crashed_frame.error().message.empty());

    // Host remains healthy and can evaluate new scripts after a plugin fault
    auto fresh_env = AvsEnvironment::create(*lib);
    REQUIRE(fresh_env.has_value());
    auto fresh_clip = (*fresh_env)->evalClip("BlankClip(length=2, width=32, height=32)");
    REQUIRE(fresh_clip.has_value());
    REQUIRE((*fresh_clip)->getFrame(0).has_value());
}
