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

    const auto funcs = parseAvsiFunctions(avsi, "helpers.avsi", "C:/Plugins/helpers.avsi");
    REQUIRE(funcs.size() == 2);

    REQUIRE(funcs[0].name == "MySharpen");
    REQUIRE(funcs[0].origin_file == "helpers.avsi");
    REQUIRE(funcs[0].origin_path == std::filesystem::path("C:/Plugins/helpers.avsi"));
    REQUIRE(funcs[0].definition_line == 3);
    REQUIRE(funcs[0].definition_column == 18);
    REQUIRE(funcs[0].doc_comment == "Comment line");
    REQUIRE(funcs[0].params.size() == 3);
    REQUIRE(funcs[0].params[0].type == ParamType::Clip);
    REQUIRE(funcs[0].params[1].is_named);
    REQUIRE(funcs[0].params[1].name == "strength");
    REQUIRE(funcs[0].acceptsLeadingClip());

    REQUIRE(funcs[1].name == "MultiLineFilter");
    REQUIRE(funcs[1].definition_line == 7);
    REQUIRE(funcs[1].definition_column == 18);
    REQUIRE(funcs[1].doc_comment.empty());
    REQUIRE(funcs[1].params.size() == 3);
    REQUIRE(funcs[1].params[1].type == ParamType::Bool);
    REQUIRE(funcs[1].params[2].name == "mode");
}

TEST_CASE("parseAvsiFunctions extracts multi-line doc comments and skips divider banners",
          "[avs][catalog]") {
    const char* avsi =
        "############################\n"
        "# SmartDenoise - temporal cleanup\n"
        "# radius: frame window (1..4)\n"
        "# --------------------------\n"
        "function SmartDenoise(clip c, int \"radius\") {\n"
        "    return c\n"
        "}\n";

    const auto funcs = parseAvsiFunctions(avsi, "denoise.avsi", "D:/avs/denoise.avsi");
    REQUIRE(funcs.size() == 1);
    REQUIRE(funcs[0].definition_line == 5);
    REQUIRE(funcs[0].definition_column == 10);
    REQUIRE(funcs[0].doc_comment ==
            "SmartDenoise - temporal cleanup\nradius: frame window (1..4)");
}

TEST_CASE("PluginCatalog upgrades $PluginFunctions$ entries when .avsi scan adds location & docs",
          "[avs][catalog]") {
    PluginCatalog catalog;

    // Simulate AviSynth+ indexing an autoloaded .avsi function as Plugin first
    FunctionSignature pre;
    pre.name = "MyAutoHelper";
    pre.source = FunctionSource::Plugin;
    pre.raw_params = "c[amount]f";
    pre.params = parseAvsParamString(pre.raw_params);
    REQUIRE(catalog.addSignature(pre));
    REQUIRE(catalog.pluginCount() == 1);
    REQUIRE(catalog.scriptFunctionCount() == 0);

    // Now simulate scanAvsiFile finding the real .avsi definition
    const auto parsed = parseAvsiFunctions(
        "# Boosts micro-contrast\nfunction MyAutoHelper(clip src, float \"amount\") { return src }\n",
        "auto_helpers.avsi", "C:/plugins64+/auto_helpers.avsi");
    REQUIRE(parsed.size() == 1);
    REQUIRE_FALSE(catalog.addSignature(parsed[0]));

    REQUIRE(catalog.pluginCount() == 0);
    REQUIRE(catalog.scriptFunctionCount() == 1);
    const auto* found = catalog.find("myautohelper");
    REQUIRE(found != nullptr);
    REQUIRE(found->source == FunctionSource::AutoloadScript);
    REQUIRE(found->origin_file == "auto_helpers.avsi");
    REQUIRE(found->origin_path == std::filesystem::path("C:/plugins64+/auto_helpers.avsi"));
    REQUIRE(found->definition_line == 2);
    REQUIRE(found->definition_column == 10);
    REQUIRE(found->doc_comment == "Boosts micro-contrast");
    REQUIRE(found->params.size() == 2);
    REQUIRE(found->params[0].name == "src");
    REQUIRE(found->params[1].name == "amount");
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
