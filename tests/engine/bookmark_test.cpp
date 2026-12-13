#include "engine/BookmarkManager.h"

#include <catch2/catch_test_macros.hpp>

using namespace avsprism::engine;

TEST_CASE("BookmarkManager toggles, navigates, and imports/exports QPfile and OGM chapters",
          "[bookmarks]") {
    BookmarkManager mgr;
    REQUIRE(mgr.toggleBookmark(240, "Intro"));
    REQUIRE(mgr.toggleBookmark(120, "Opening"));
    REQUIRE(mgr.toggleBookmark(720, "Ending"));

    REQUIRE(mgr.bookmarks().size() == 3);
    REQUIRE(mgr.bookmarks()[0].frame == 120);
    REQUIRE(mgr.nextBookmark(0) == 120);
    REQUIRE(mgr.nextBookmark(120) == 240);
    REQUIRE(mgr.prevBookmark(720) == 240);
    REQUIRE_FALSE(mgr.prevBookmark(120).has_value());

    const std::string qp = mgr.exportQpFile();
    REQUIRE(qp == "120 I -1\n240 I -1\n720 I -1\n");

    const std::string ogm = mgr.exportOgmChapters(24.0);
    REQUIRE(ogm.find("CHAPTER01=00:00:05.000") != std::string::npos);
    REQUIRE(ogm.find("CHAPTER01NAME=Opening") != std::string::npos);

    BookmarkManager imported;
    REQUIRE(imported.importBookmarksText(qp) == 3);
    REQUIRE(imported.hasBookmark(240));
    REQUIRE_FALSE(imported.toggleBookmark(240));
    REQUIRE_FALSE(imported.hasBookmark(240));
}

TEST_CASE("BookmarkManager formats AviSynth Trim expressions and inverts cut ranges",
          "[bookmarks][trim]") {
    BookmarkManager mgr;
    mgr.addTrimRange(100, 199);
    mgr.addTrimRange(300, 399);
    REQUIRE(mgr.formatAvsTrimExpression() == "Trim(100, 199) ++ Trim(300, 399)");

    mgr.invertTrimRanges(500);
    REQUIRE(mgr.formatAvsTrimExpression() ==
            "Trim(0, 99) ++ Trim(200, 299) ++ Trim(400, 499)");
}
