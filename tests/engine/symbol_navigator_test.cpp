#include "engine/SymbolNavigator.h"

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <filesystem>
#include <fstream>

using namespace avsprism::avs;
using namespace avsprism::engine;

namespace {

struct TempWorkspace {
    std::filesystem::path root;

    TempWorkspace() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        root = std::filesystem::temp_directory_path() /
               ("avsprism_symnav_test_" + std::to_string(stamp));
        std::filesystem::create_directories(root);
    }

    ~TempWorkspace() {
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
    }

    std::filesystem::path write(const std::filesystem::path& rel, std::string_view text) const {
        const auto full = root / rel;
        std::filesystem::create_directories(full.parent_path());
        std::ofstream out(full, std::ios::binary | std::ios::trunc);
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
        return full;
    }
};

}  // namespace

TEST_CASE("SymbolNavigator resolves local, transitive Import(), cyclic, and unsaved definitions",
          "[engine][navigator]") {
    TempWorkspace ws;
    const auto deep_path = ws.write(
        "sub/math.avsi",
        "# Computes boosted luma gamma\n"
        "global g_boost = 1.25\n"
        "function DeepGamma(clip c, float \"gamma\") {\n"
        "    return c\n"
        "}\n");
    const auto helpers_path = ws.write(
        "helpers.avsi",
        "Import(\"sub/math.avsi\")\n"
        "Import(\"main.avs\")\n"  // deliberate cycle back to root!
        "# Edge-aware sharpening helper\n"
        "function MySharp(clip c, float \"strength\") {\n"
        "    return DeepGamma(c, gamma=strength)\n"
        "}\n");
    const std::string main_script =
        "Import(\"helpers.avsi\")\n"
        "src = BlankClip()\n"
        "function LocalTrim(clip c) { return c }\n"
        "out = src.MySharp(strength=g_boost)\n"
        "out = out.DeepGamma(gamma=1.1)\n"
        "out = LocalTrim(out)\n";
    const auto main_path = ws.write("main.avs", main_script);

    NavigationContext ctx;
    ctx.script_utf8 = main_script;
    ctx.current_file_path = main_path;

    // 1. Direct Import("helpers.avsi") string literal -> helpers.avsi:1:1
    const auto imp_off = main_script.find("helpers.avsi") + 3;
    const auto imp_def = SymbolNavigator::resolveDefinition(ctx, imp_off);
    REQUIRE(imp_def.has_value());
    REQUIRE(imp_def->kind == SymbolKind::ImportFile);
    REQUIRE(std::filesystem::equivalent(imp_def->file_path, helpers_path));
    REQUIRE(imp_def->line == 1);
    REQUIRE(imp_def->column == 1);

    // 2. Imported function MySharp (case-insensitive, OOP call)
    const auto sharp_off = main_script.find("MySharp") + 2;
    const auto sharp_def = SymbolNavigator::resolveDefinition(ctx, sharp_off);
    REQUIRE(sharp_def.has_value());
    REQUIRE(sharp_def->kind == SymbolKind::ImportedFunction);
    REQUIRE(std::filesystem::equivalent(sharp_def->file_path, helpers_path));
    REQUIRE(sharp_def->line == 4);
    REQUIRE(sharp_def->column == 10);

    // 3. Multi-hop transitive Import() function DeepGamma with cycle guard
    const auto deep_off = main_script.find("DeepGamma") + 1;
    const auto deep_def = SymbolNavigator::resolveDefinition(ctx, deep_off);
    REQUIRE(deep_def.has_value());
    REQUIRE(deep_def->kind == SymbolKind::ImportedFunction);
    REQUIRE(std::filesystem::equivalent(deep_def->file_path, deep_path));
    REQUIRE(deep_def->line == 3);
    REQUIRE(deep_def->column == 10);

    // 4. Transitive imported global variable g_boost
    const auto glob_off = main_script.find("g_boost") + 2;
    const auto glob_def = SymbolNavigator::resolveDefinition(ctx, glob_off);
    REQUIRE(glob_def.has_value());
    REQUIRE(glob_def->kind == SymbolKind::ImportedGlobalVariable);
    REQUIRE(std::filesystem::equivalent(glob_def->file_path, deep_path));
    REQUIRE(glob_def->line == 2);
    REQUIRE(glob_def->column == 8);

    // 5. Local function and local variable
    const auto local_fn_off = main_script.rfind("LocalTrim") + 2;
    const auto local_fn_def = SymbolNavigator::resolveDefinition(ctx, local_fn_off);
    REQUIRE(local_fn_def.has_value());
    REQUIRE(local_fn_def->kind == SymbolKind::LocalFunction);
    REQUIRE(local_fn_def->is_current_file);
    REQUIRE(local_fn_def->line == 3);

    const auto var_off = main_script.find("src.MySharp") + 1;
    const auto var_def = SymbolNavigator::resolveDefinition(ctx, var_off);
    REQUIRE(var_def.has_value());
    REQUIRE(var_def->kind == SymbolKind::LocalVariable);
    REQUIRE(var_def->is_current_file);
    REQUIRE(var_def->line == 2);
    REQUIRE(var_def->column == 1);

    // 6. Unsaved open-tab buffer override finds brand-new function not yet written to disk
    const std::string unsaved_call = "Import(\"helpers.avsi\")\nUnsavedFilter(last)\n";
    NavigationContext live_ctx;
    live_ctx.script_utf8 = unsaved_call;
    live_ctx.current_file_path = main_path;
    live_ctx.open_buffer_reader = [&](const std::filesystem::path& p) -> std::optional<std::string> {
        std::error_code ec;
        if (std::filesystem::equivalent(p, helpers_path, ec)) {
            return "# Live buffer doc\nfunction UnsavedFilter(clip c) { return c }\n";
        }
        return std::nullopt;
    };
    const auto live_def =
        SymbolNavigator::resolveDefinition(live_ctx, unsaved_call.find("UnsavedFilter") + 3);
    REQUIRE(live_def.has_value());
    REQUIRE(live_def->kind == SymbolKind::ImportedFunction);
    REQUIRE(live_def->line == 2);
    REQUIRE(live_def->column == 10);
}

TEST_CASE("SymbolNavigator builds rich hover info for built-ins, autoload .avsi, imports, and skips comments",
          "[engine][navigator]") {
    TempWorkspace ws;
    const auto auto_avsi = ws.write(
        "autoload/auto_fx.avsi",
        "# Soft glow bloom effect\n"
        "function AutoGlow(clip c, float \"radius\") { return c }\n");
    (void)ws.write(
        "autoload/imp_lib.avsi",
        "# Color utility\n"
        "function ImpUtil(clip c) { return c }\n");

    PluginCatalog catalog;
    FunctionSignature tweak_sig;
    tweak_sig.name = "Tweak";
    tweak_sig.source = FunctionSource::Internal;
    tweak_sig.params = parseAvsParamString("c[hue]f[sat]f[bright]f[cont]f");
    REQUIRE(catalog.addSignature(tweak_sig));
    catalog.scanAvsiFile(auto_avsi);

    AutocompleteEngine ac;
    ac.setCatalog(std::move(catalog));
    FunctionDocs docs;
    docs.loadCoreDefaults();

    const std::string script =
        "# Tweak comment should not trigger hover\n"
        "Import(\"imp_lib.avsi\")\n"
        "clip1 = BlankClip().Tweak(hue=10.0).AutoGlow(radius=2.0)\n"
        "Subtitle(clip1, \"Tweak\")\n";

    NavigationContext ctx;
    ctx.script_utf8 = script;
    ctx.autoload_dirs = {ws.root / "autoload"};
    ctx.autocomplete = &ac;
    ctx.docs = &docs;

    // Built-in filter hover has FunctionDocs summary & parameter ranges, not navigable
    const auto tweak_off = script.find(".Tweak(") + 2;
    REQUIRE_FALSE(SymbolNavigator::resolveDefinition(ctx, tweak_off).has_value());
    const auto tweak_hover = SymbolNavigator::resolveHover(ctx, tweak_off);
    REQUIRE(tweak_hover.has_value());
    REQUIRE(tweak_hover->kind == SymbolKind::InternalFilter);
    REQUIRE(tweak_hover->badge == "Internal");
    REQUIRE_FALSE(tweak_hover->navigable);
    REQUIRE_FALSE(tweak_hover->summary.empty());
    REQUIRE(tweak_hover->params.size() >= 3);
    REQUIRE(tweak_hover->params[1].name == "hue");
    REQUIRE(tweak_hover->params[1].range_text == "-180 .. 180");

    // Autoload .avsi function (not explicitly Import()ed) is navigable AND carries '#' doc comment
    const auto auto_off = script.find("AutoGlow") + 2;
    const auto auto_def = SymbolNavigator::resolveDefinition(ctx, auto_off);
    REQUIRE(auto_def.has_value());
    REQUIRE(auto_def->kind == SymbolKind::AutoloadAvsiFunction);
    REQUIRE(std::filesystem::equivalent(auto_def->file_path, auto_avsi));
    REQUIRE(auto_def->line == 2);

    const auto auto_hover = SymbolNavigator::resolveHover(ctx, auto_off);
    REQUIRE(auto_hover.has_value());
    REQUIRE(auto_hover->navigable);
    REQUIRE(auto_hover->badge == "Autoload .avsi");
    REQUIRE(auto_hover->summary == "Soft glow bloom effect");
    REQUIRE(auto_hover->location_text.find("auto_fx.avsi:2") != std::string::npos);

    // Import path hover lists defined function names
    const auto imp_hover = SymbolNavigator::resolveHover(ctx, script.find("imp_lib.avsi") + 2);
    REQUIRE(imp_hover.has_value());
    REQUIRE(imp_hover->kind == SymbolKind::ImportFile);
    REQUIRE(imp_hover->navigable);
    REQUIRE(imp_hover->summary.find("ImpUtil") != std::string::npos);

    // Comment, non-Import string literal, and numbers produce no hover/def
    REQUIRE_FALSE(SymbolNavigator::resolveHover(ctx, script.find("Tweak comment") + 2).has_value());
    REQUIRE_FALSE(SymbolNavigator::resolveHover(ctx, script.find("\"Tweak\"") + 2).has_value());
    REQUIRE_FALSE(SymbolNavigator::resolveHover(ctx, script.find("10.0") + 1).has_value());
}
