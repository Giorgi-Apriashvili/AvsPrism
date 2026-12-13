#include "avs/AvsClip.h"
#include "avs/AvsEnvironment.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <vector>

using namespace avsprism::avs;

TEST_CASE("parseAvsError extracts file, line, column, and clean summary", "[avs][error]") {
    const auto err1 = parseAvsError(
        "Script error: syntax error\n(E:\\Scripts\\demo.avs, line 14, column 9)");
    REQUIRE(err1.message == "Script error: syntax error");
    REQUIRE(err1.file == "E:\\Scripts\\demo.avs");
    REQUIRE(err1.line == 14);
    REQUIRE(err1.column == 9);

    const auto err2 = parseAvsError("I don't know what 'foo' means.\n(<unsaved>, line 3)");
    REQUIRE(err2.file == "<unsaved>");
    REQUIRE(err2.line == 3);
    REQUIRE(err2.column == 0);
}

TEST_CASE("AvsEnvironment evaluates scripts, 64-bit values, and error diagnostics", "[avs][env]") {
    auto lib = AvsLibrary::load();
    REQUIRE(lib.has_value());
    auto env = AvsEnvironment::create(*lib);
    REQUIRE(env.has_value());

    // 64-bit int and double fidelity (v11+)
    auto big_int = (*env)->evalScript("4294967297");
    REQUIRE(big_int.has_value());
    REQUIRE(big_int->kind == EvalValueKind::Int);
    REQUIRE(big_int->int_value == 4294967297LL);

    auto prec_dbl = (*env)->evalScript("1.0 / 3.0");
    REQUIRE(prec_dbl.has_value());
    REQUIRE(prec_dbl->kind == EvalValueKind::Float);
    REQUIRE(prec_dbl->float_value == Catch::Approx(1.0 / 3.0).epsilon(1e-12));

    // ScriptName / ScriptFile propagation
    auto name_res = (*env)->evalScript("ScriptFile()", "E:/FakeDir/my_script.avs");
    REQUIRE(name_res.has_value());
    REQUIRE(name_res->kind == EvalValueKind::String);
    REQUIRE(name_res->string_value == "my_script.avs");

    // Syntax / runtime error reports exact line
    auto bad = (*env)->evalClip("a = 1\nb = unknown_filter_xyz()\nreturn b", "broken.avs");
    REQUIRE_FALSE(bad.has_value());
    REQUIRE(bad.error().line == 2);
    REQUIRE(bad.error().file == "broken.avs");
}

TEST_CASE("AvsClip decodes frames across all AviSynth+ 3.7.6 pixel formats", "[avs][clip]") {
    auto lib = AvsLibrary::load();
    REQUIRE(lib.has_value());
    auto env = AvsEnvironment::create(*lib);
    REQUIRE(env.has_value());

    const std::array<const char*, 18> formats = {
        "YV12",     "YV16",      "YV24",       "Y8",         "YUY2",      "RGB24",
        "RGB32",    "RGB48",     "RGB64",      "YUV420P10",  "YUV422P12", "YUV444P16",
        "YUV420PS", "YUVA444P10","RGBP16",     "RGBAPS",     "YUV440P10", "YA16",
    };

    for (const char* fmt_name : formats) {
        INFO("Testing pixel format: " << fmt_name);
        const std::string script =
            std::string("BlankClip(length=5, width=64, height=32, pixel_type=\"") + fmt_name +
            "\", color=$204060)";
        auto clip = (*env)->evalClip(script);
        REQUIRE(clip.has_value());
        REQUIRE((*clip)->info().width == 64);
        REQUIRE((*clip)->info().height == 32);
        REQUIRE((*clip)->info().format.isValid());

        auto frame = (*clip)->getFrame(2, 1);
        REQUIRE(frame.has_value());
        REQUIRE((*frame)->isValid());
        REQUIRE((*frame)->frame_number == 2);
        REQUIRE((*frame)->samplePixel(10, 10).valid);
    }
}

TEST_CASE("AvsClip reads v9-v14 frame properties, audio samples, and Prefetch MT clips",
          "[avs][clip][mt]") {
    auto lib = AvsLibrary::load();
    REQUIRE(lib.has_value());
    auto env = AvsEnvironment::create(*lib);
    REQUIRE(env.has_value());

    const char* script = R"(
        ColorBarsHD(width=128, height=72)
        ConvertToYUV420(matrix="Rec709")
        ConvertBits(10)
        propSet("_Matrix", 1)
        propSet("_ColorRange", 1)
        propSet("_ChromaLocation", 0)
        propSet("AvsPrismTag", "hello_utf8")
        propSet("AvsPrismGain", 2.5)
        Prefetch(4)
    )";

    auto clip = (*env)->evalClip(script);
    REQUIRE(clip.has_value());
    REQUIRE((*clip)->info().has_video);
    REQUIRE((*clip)->info().has_audio);
    REQUIRE((*clip)->info().format.name == "YUV420P10");

    auto frame = (*clip)->getFrame(15, 7);
    REQUIRE(frame.has_value());
    REQUIRE((*frame)->properties.matrix() == 1);
    REQUIRE((*frame)->properties.colorRange() == 1);
    REQUIRE((*frame)->properties.chromaLocation() == 0);
    REQUIRE((*frame)->properties.getString("AvsPrismTag") == "hello_utf8");
    REQUIRE((*frame)->properties.getFloat("AvsPrismGain").value_or(0.0) == Catch::Approx(2.5));

    const int bytes_per_sample =
        audioSampleByteSize((*clip)->info().audio_sample_type) * (*clip)->info().audio_channels;
    REQUIRE(bytes_per_sample > 0);
    std::vector<std::uint8_t> pcm(static_cast<std::size_t>(bytes_per_sample) * 512, 0);
    auto audio_res = (*clip)->getAudio(pcm.data(), 0, 512);
    REQUIRE(audio_res.has_value());
}
