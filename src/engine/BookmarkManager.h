#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace avsprism::engine {

struct Bookmark {
    int frame = 0;
    std::string title;
};

struct TrimRange {
    int start_frame = 0;
    int end_frame = 0;  // Inclusive, matching AviSynth+ Trim(first, last)
};

class BookmarkManager final {
public:
    bool toggleBookmark(int frame, std::string title = {});
    bool renameBookmark(int frame, std::string title);
    void clearBookmarks() noexcept { bookmarks_.clear(); }

    [[nodiscard]] bool hasBookmark(int frame) const noexcept;
    [[nodiscard]] std::optional<int> nextBookmark(int current_frame) const noexcept;
    [[nodiscard]] std::optional<int> prevBookmark(int current_frame) const noexcept;
    [[nodiscard]] const std::vector<Bookmark>& bookmarks() const noexcept { return bookmarks_; }

    void addTrimRange(int start_frame, int end_frame);
    void removeTrimRange(std::size_t index);
    void clearTrimRanges() noexcept { trims_.clear(); }
    void invertTrimRanges(int total_frames);
    [[nodiscard]] const std::vector<TrimRange>& trimRanges() const noexcept { return trims_; }

    // Generates "Trim(a, b) ++ Trim(c, d)" (or empty string if no ranges).
    [[nodiscard]] std::string formatAvsTrimExpression() const;

    // Export x264/x265 QPfile ("<frame> I -1") and OGM chapters.
    [[nodiscard]] std::string exportQpFile() const;
    [[nodiscard]] std::string exportOgmChapters(double fps) const;

    // Imports bookmarks from QPfiles, plain frame lists, or "<frame> <title>" lines.
    std::size_t importBookmarksText(std::string_view text);

private:
    std::vector<Bookmark> bookmarks_;
    std::vector<TrimRange> trims_;
};

}  // namespace avsprism::engine
