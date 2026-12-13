#include "engine/SessionStore.h"

#include <catch2/catch_test_macros.hpp>

using namespace avsprism::engine;

TEST_CASE("SessionStore atomically saves and recovers multi-tab unsaved scripts and settings",
          "[engine][session_store]") {
    const auto tmp = std::filesystem::temp_directory_path() / "avsprism_session_test" / "s.avsprism";
    std::error_code ec;
    std::filesystem::remove_all(tmp.parent_path(), ec);

    SessionSnapshot orig;
    orig.dark_theme = false;
    orig.active_tab_index = 1;
    orig.autoload_dirs = {R"(C:\AviSynthPlugins\Custom)"};
    orig.tabs = {
        {
            .title = "Demo.avs",
            .file_path = R"(E:\Videos\Demo.avs)",
            .script_text = "ColorBarsHD()\n# line 2 with \"quotes\" & [<\"Hue\", -180, 180, 0>]\n",
            .current_frame = 42,
            .dirty = false,
        },
        {
            .title = "Untitled 2.avs",
            .file_path = {},
            .script_text = "BlankClip()\r\nPrefetch(4)\r\n",
            .current_frame = 128,
            .dirty = true,
        },
    };

    REQUIRE(SessionStore::save(tmp, orig).has_value());
    auto loaded = SessionStore::load(tmp);
    REQUIRE(loaded.has_value());
    REQUIRE(loaded->dark_theme == false);
    REQUIRE(loaded->active_tab_index == 1);
    REQUIRE(loaded->autoload_dirs.size() == 1);
    REQUIRE(loaded->tabs.size() == 2);
    REQUIRE(loaded->tabs[0].title == "Demo.avs");
    REQUIRE(loaded->tabs[0].current_frame == 42);
    REQUIRE(loaded->tabs[0].script_text == orig.tabs[0].script_text);
    REQUIRE(loaded->tabs[1].dirty == true);
    REQUIRE(loaded->tabs[1].script_text == orig.tabs[1].script_text);

    std::filesystem::remove_all(tmp.parent_path(), ec);
}
