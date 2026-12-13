#include "avs/PluginCatalog.h"

#include <catch2/catch_test_macros.hpp>

using namespace avsprism::avs;

TEST_CASE("parseAvsParamString handles all AviSynth+ DSL parameter types and quantifiers",
          "[avs][catalog]") {
    const auto params = parseAvsParamString("c[target_width]i[target_height]i[b]f[c]f[args].*s+n[a]a");
    REQUIRE(params.size() == 9);

    REQUIRE(params[0].type == ParamType::Clip);
    REQUIRE_FALSE(params[0].is_named);

    REQUIRE(params[1].type == ParamType::Int);
    REQUIRE(params[1].is_named);
    REQUIRE(params[1].name == "target_width");

    REQUIRE(params[3].type == ParamType::Float);
    REQUIRE(params[3].name == "b");

    REQUIRE(params[5].type == ParamType::Any);
    REQUIRE(params[5].arity == ParamArity::ZeroOrMore);
    REQUIRE(params[5].name == "args");

    REQUIRE(params[6].type == ParamType::String);
    REQUIRE(params[6].arity == ParamArity::OneOrMore);

    REQUIRE(params[7].type == ParamType::Func);
    REQUIRE(params[8].type == ParamType::Array);
    REQUIRE(params[8].name == "a");
}

TEST_CASE("parseAvsiFunctions extracts single-line and multi-line .avsi user functions",
          "[avs][catalog]") {
    const char* avsi = R"(
        # Comment line
        function MySharpen(clip c, float "strength", int "radius") {
            return c
        }

        FUNCTION MultiLineFilter(
            clip src, # source clip
            bool "chroma",
            string "mode"
        ) {
            return src
        }
    )";

    const auto funcs = parseAvsiFunctions(avsi, "helpers.avsi");
    REQUIRE(funcs.size() == 2);

    REQUIRE(funcs[0].name == "MySharpen");
    REQUIRE(funcs[0].origin_file == "helpers.avsi");
    REQUIRE(funcs[0].params.size() == 3);
    REQUIRE(funcs[0].params[0].type == ParamType::Clip);
    REQUIRE(funcs[0].params[1].is_named);
    REQUIRE(funcs[0].params[1].name == "strength");
    REQUIRE(funcs[0].acceptsLeadingClip());

    REQUIRE(funcs[1].name == "MultiLineFilter");
    REQUIRE(funcs[1].params.size() == 3);
    REQUIRE(funcs[1].params[1].type == ParamType::Bool);
    REQUIRE(funcs[1].params[2].name == "mode");
}

TEST_CASE("PluginCatalog introspects live AviSynth+ internals and system autoload plugins",
          "[avs][catalog]") {
    auto lib = AvsLibrary::load();
    REQUIRE(lib.has_value());
    auto env = AvsEnvironment::create(*lib);
    REQUIRE(env.has_value());

    PluginCatalog catalog;
    catalog.populateFromEnvironment(**env);

    // AviSynth+ has hundreds of built-in internal functions
    REQUIRE(catalog.internalCount() > 150);

    const auto* resize = catalog.find("bicubicresize");  // case-insensitive
    REQUIRE(resize != nullptr);
    REQUIRE(resize->source == FunctionSource::Internal);
    REQUIRE(resize->acceptsLeadingClip());
    REQUIRE(resize->params.size() >= 3);

    const auto* blank = catalog.find("BlankClip");
    REQUIRE(blank != nullptr);
    REQUIRE_FALSE(blank->params.empty());

    // System autoload plugins64+ (e.g. ImageSeq, DirectShowSource, TimeStretch, ConvertStacked)
    REQUIRE(catalog.pluginCount() > 0);
    const auto* img_src = catalog.find("ImageSource");
    REQUIRE(img_src != nullptr);
    REQUIRE(img_src->source == FunctionSource::Plugin);
    REQUIRE_FALSE(img_src->params.empty());
}
