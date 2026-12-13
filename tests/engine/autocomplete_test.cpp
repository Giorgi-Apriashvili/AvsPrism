#include "avs/AvsClip.h"
#include "avs/AvsEnvironment.h"
#include "engine/AutocompleteEngine.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <format>

using namespace avsprism::avs;
using namespace avsprism::engine;

TEST_CASE("AutocompleteEngine fuzzy-matches CamelCase filters and prioritizes live plugins",
          "[engine][autocomplete]") {
    auto lib = AvsLibrary::load();
    REQUIRE(lib.has_value());
    auto env = AvsEnvironment::create(*lib);
    REQUIRE(env.has_value());

    PluginCatalog catalog;
    catalog.populateFromEnvironment(**env);

    // Dynamically load our native C++ test plugin and merge into AutocompleteEngine
    const std::string load_script =
        std::format("LoadPlugin(\"{}\")\nreturn 0", AVSPRISM_TEST_CPP_PLUGIN_PATH);
    REQUIRE((*env)->evalScript(load_script).has_value());
    const auto added = catalog.mergeFromEnvironment(**env);

    AutocompleteEngine engine;
    engine.setCatalog(std::move(catalog));
    engine.mergeSignatures(added);

    // Fuzzy CamelCase match: "pcg" -> PrismCppGain
    const std::string s1 = "src.pcg";
    const auto r1 = engine.complete(s1, s1.size());
    REQUIRE_FALSE(r1.items.empty());
    REQUIRE(r1.items[0].label == "PrismCppGain");
    REQUIRE(r1.items[0].kind == CompletionKind::Plugin);

    // Named parameter completion inside PrismCppGain(...)
    const std::string s2 = "src.PrismCppGain(del";
    const auto r2 = engine.complete(s2, s2.size());
    REQUIRE_FALSE(r2.items.empty());
    REQUIRE(r2.items[0].label == "delta=");
    REQUIRE(r2.items[0].kind == CompletionKind::NamedParam);

    // Used named parameter 'delta' is excluded on subsequent arg
    const std::string s3 = "src.PrismCppGain(delta=10, wr";
    const auto r3 = engine.complete(s3, s3.size());
    REQUIRE_FALSE(r3.items.empty());
    REQUIRE(r3.items[0].label == "write_props=");

    // Calltip active parameter accounts for OOP leading clip
    const auto tip_oop = engine.resolveCalltip("src.PrismCppGain(20, ", 21);
    REQUIRE(tip_oop.has_value());
    REQUIRE(tip_oop->is_oop_call);
    REQUIRE(tip_oop->active_param_index == 2);  // clip(0), delta(1), write_props(2)

    const auto tip_named = engine.resolveCalltip("PrismCppGain(src, write_props=", 30);
    REQUIRE(tip_named.has_value());
    REQUIRE(tip_named->active_param_index == 2);
}

TEST_CASE("AutocompleteEngine completes local functions, variables, and AvsPmod slider snippets",
          "[engine][autocomplete]") {
    AutocompleteEngine engine;
    const std::string script = R"(
        clip_main = ColorBars()
        function MyCustomSharpen(clip c, float "amt") { return c }
        MyCus
    )";
    const auto pos = script.find("MyCus") + 5;
    const auto r = engine.complete(script, pos);
    REQUIRE_FALSE(r.items.empty());
    REQUIRE(r.items[0].label == "MyCustomSharpen");
    REQUIRE(r.items[0].kind == CompletionKind::ScriptFunction);

    const std::string slider_s = "Blur([<";
    const auto rs = engine.complete(slider_s, slider_s.size());
    REQUIRE_FALSE(rs.items.empty());
    REQUIRE(rs.items[0].kind == CompletionKind::Snippet);
    REQUIRE(rs.items[0].insert_text.ends_with(">]"));
}

TEST_CASE("AutocompleteEngine suppresses numbers/decimals and handles mid-word replacement",
          "[engine][autocomplete]") {
    AutocompleteEngine engine;
    PluginCatalog cat;
    cat.addSignature(FunctionSignature{
        .name = "Tweak",
        .raw_params = "c[hue]f[sat]f",
        .source = FunctionSource::Internal,
        .params = parseAvsParamString("c[hue]f[sat]f"),
    });
    cat.addSignature(FunctionSignature{
        .name = "ConvertToRGB24",
        .raw_params = "c",
        .source = FunctionSource::Internal,
        .params = parseAvsParamString("c"),
    });
    engine.setCatalog(std::move(cat));

    // Typing numbers or floating point dots must NOT pop up completions
    const std::string num_script = "Tweak(sat=1.)";
    REQUIRE(engine.complete(num_script, 12).items.empty());
    const std::string int_script = "BlankClip(width=24";
    REQUIRE(engine.complete(int_script, int_script.size()).items.empty());

    // Mid-word completion replaces the full identifier token
    const std::string mid = "ConvToRGB";
    const auto r_mid = engine.complete(mid, 4);
    REQUIRE(r_mid.context.replace_start == 0);
    REQUIRE(r_mid.context.replace_end == mid.size());
}
