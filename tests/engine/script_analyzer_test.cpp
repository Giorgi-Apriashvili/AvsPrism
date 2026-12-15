#include "engine/ScriptAnalyzer.h"

#include <catch2/catch_test_macros.hpp>

using namespace avsprism::avs;
using namespace avsprism::engine;

TEST_CASE("ScriptAnalyzer extracts local functions, variables, and LoadPlugin/Import directives",
          "[engine][analyzer]") {
    const char* script = R"(
        LoadPlugin("C:/Plugins/ffms2.dll")
        Import("helpers.avsi")
        global g_gain = 1.5
        src = FFVideoSource("clip.mkv")
        count = 42
        title = "demo"

        function MyDen(clip c, int "radius", float "sigma") {
            return c
        }
    )";

    const auto a = ScriptAnalyzer::analyze(script);
    REQUIRE(a.load_plugin_paths.size() == 1);
    REQUIRE(a.load_plugin_paths[0] == "C:/Plugins/ffms2.dll");
    REQUIRE(a.import_paths.size() == 1);
    REQUIRE(a.import_paths[0] == "helpers.avsi");
    REQUIRE(a.import_directives.size() == 1);
    REQUIRE(a.import_directives[0].raw_path == "helpers.avsi");
    REQUIRE(a.import_directives[0].line == 3);
    REQUIRE(std::string_view(script).substr(a.import_directives[0].path_start,
                                            a.import_directives[0].path_end -
                                                a.import_directives[0].path_start) ==
            "helpers.avsi");
    REQUIRE(a.local_functions.size() == 1);
    REQUIRE(a.local_functions[0].name == "MyDen");
    REQUIRE(a.local_functions[0].source == FunctionSource::LocalScript);
    REQUIRE(a.local_functions[0].definition_line == 9);
    REQUIRE(a.local_functions[0].definition_column == 18);

    REQUIRE(a.variables.size() == 4);
    REQUIRE(a.variables[0].name == "g_gain");
    REQUIRE(a.variables[0].is_global);
    REQUIRE(a.variables[0].line == 4);
    REQUIRE(a.variables[0].column == 16);
    REQUIRE(a.variables[0].inferred_type == ParamType::Float);
    REQUIRE(a.variables[1].name == "src");
    REQUIRE(a.variables[1].line == 5);
    REQUIRE(a.variables[1].column == 9);
    REQUIRE(a.variables[1].inferred_type == ParamType::Clip);
    REQUIRE(a.variables[2].inferred_type == ParamType::Int);
    REQUIRE(a.variables[3].inferred_type == ParamType::String);
}

TEST_CASE("ScriptAnalyzer resolves OOP chains, nested call args, string paths, and slider tags",
          "[engine][analyzer]") {
    // OOP member after '.'
    const std::string s1 = "src.Bicub";
    const auto c1 = ScriptAnalyzer::analyzeCursor(s1, s1.size());
    REQUIRE(c1.kind == CursorKind::OopMember);
    REQUIRE(c1.prefix == "Bicub");
    REQUIRE(c1.replace_start == 4);

    // Nested OOP call argument index + used named parameters
    const std::string s2 = "Overlay(a, b.BicubicResize(1280, b=0.33, c=";
    const auto c2 = ScriptAnalyzer::analyzeCursor(s2, s2.size());
    REQUIRE(c2.active_call.has_value());
    REQUIRE(c2.active_call->callee_name == "BicubicResize");
    REQUIRE(c2.active_call->is_oop_call);
    REQUIRE(c2.active_call->active_arg_index == 2);
    REQUIRE(c2.active_call->active_named_param == "c");
    REQUIRE(c2.active_call->used_named_params == std::vector<std::string>{"b"});

    // Path completion inside LoadPlugin("...")
    const std::string s3 = "LoadPlugin(\"C:/Plugins/ffm";
    const auto c3 = ScriptAnalyzer::analyzeCursor(s3, s3.size());
    REQUIRE(c3.kind == CursorKind::StringPath);
    REQUIRE(c3.string_callee == "LoadPlugin");
    REQUIRE(c3.prefix == "C:/Plugins/ffm");

    // AvsPmod slider tag
    const std::string s4 = "Blur([<\"rad";
    const auto c4 = ScriptAnalyzer::analyzeCursor(s4, s4.size());
    REQUIRE(c4.kind == CursorKind::SliderTag);

    // Comment suppresses completion
    const std::string s5 = "# Bicub";
    const auto c5 = ScriptAnalyzer::analyzeCursor(s5, s5.size());
    REQUIRE(c5.kind == CursorKind::Comment);
}
