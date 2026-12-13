#include "engine/AvsLexer.h"

#include <catch2/catch_test_macros.hpp>

using namespace avsprism::avs;
using namespace avsprism::engine;

TEST_CASE("AvsLexer classifies plugins, internals, sliders, strings, and fold blocks",
          "[engine][lexer]") {
    AvsLexer lexer;
    lexer.setCatalogFunctions({
        FunctionSignature{.name = "ColorBarsHD", .source = FunctionSource::Internal},
        FunctionSignature{.name = "PrismCppGain", .source = FunctionSource::Plugin},
        FunctionSignature{.name = "QTGMC", .source = FunctionSource::AutoloadScript},
    });

    const std::string src =
        "# header\n"
        "function MyFn(clip c) {\n"
        "    return c.PrismCppGain([<\"Delta\", 0, 50, 10>])\n"
        "}\n"
        "ColorBarsHD().QTGMC()\n";

    const auto lexed = lexer.lex(src);
    REQUIRE(lexed.styles.size() == src.size());
    REQUIRE(lexed.line_fold_levels.size() >= 5);

    REQUIRE(lexed.styles[src.find("# header")] == static_cast<std::uint8_t>(AvsStyleId::Comment));
    REQUIRE(lexed.styles[src.find("function")] == static_cast<std::uint8_t>(AvsStyleId::Keyword));
    REQUIRE(lexed.styles[src.find("PrismCppGain")] ==
            static_cast<std::uint8_t>(AvsStyleId::PluginFilter));
    REQUIRE(lexed.styles[src.find("[<\"Delta\"")] ==
            static_cast<std::uint8_t>(AvsStyleId::SliderTag));
    REQUIRE(lexed.styles[src.find("ColorBarsHD")] ==
            static_cast<std::uint8_t>(AvsStyleId::InternalFilter));
    REQUIRE(lexed.styles[src.find("QTGMC")] ==
            static_cast<std::uint8_t>(AvsStyleId::ScriptFunction));

    // Line 1 ("function MyFn(clip c) {") is a fold header!
    REQUIRE((lexed.line_fold_levels[1] & AvsLexer::kFoldHeaderFlag) != 0);
    REQUIRE((lexed.line_fold_levels[2] & ~AvsLexer::kFoldHeaderFlag) > AvsLexer::kFoldBase);
}
