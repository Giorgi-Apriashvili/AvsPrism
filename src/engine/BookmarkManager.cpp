#include "engine/BookmarkManager.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace avsprism::engine {

bool BookmarkManager::toggleBookmark(int frame, std::string title) {
    if (frame < 0) {
        return false;
    }
    auto it = std::find_if(bookmarks_.begin(), bookmarks_.end(),
                           [frame](const Bookmark& b) { return b.frame == frame; });
    if (it != bookmarks_.end()) {
        bookmarks_.erase(it);
        return false;
    }
    bookmarks_.push_back(Bookmark{frame, std::move(title)});
    std::sort(bookmarks_.begin(), bookmarks_.end(),
              [](const Bookmark& a, const Bookmark& b) { return a.frame < b.frame; });
    return true;
}

bool BookmarkManager::renameBookmark(int frame, std::string title) {
    for (auto& b : bookmarks_) {
        if (b.frame == frame) {
            b.title = std::move(title);
            return true;
        }
    }
    return false;
}

bool BookmarkManager::hasBookmark(int frame) const noexcept {
    return std::any_of(bookmarks_.begin(), bookmarks_.end(),
                       [frame](const Bookmark& b) { return b.frame == frame; });
}

std::optional<int> BookmarkManager::nextBookmark(int current_frame) const noexcept {
    for (const auto& b : bookmarks_) {
        if (b.frame > current_frame) {
            return b.frame;
        }
    }
    return std::nullopt;
}

std::optional<int> BookmarkManager::prevBookmark(int current_frame) const noexcept {
    for (auto it = bookmarks_.rbegin(); it != bookmarks_.rend(); ++it) {
        if (it->frame < current_frame) {
            return it->frame;
        }
    }
    return std::nullopt;
}

void BookmarkManager::addTrimRange(int start_frame, int end_frame) {
    if (start_frame < 0 || end_frame < 0) {
        return;
    }
    if (start_frame > end_frame) {
        std::swap(start_frame, end_frame);
    }
    trims_.push_back(TrimRange{start_frame, end_frame});
    std::sort(trims_.begin(), trims_.end(), [](const TrimRange& a, const TrimRange& b) {
        return a.start_frame < b.start_frame ||
               (a.start_frame == b.start_frame && a.end_frame < b.end_frame);
    });
}

void BookmarkManager::removeTrimRange(std::size_t index) {
    if (index < trims_.size()) {
        trims_.erase(trims_.begin() + static_cast<std::ptrdiff_t>(index));
    }
}

void BookmarkManager::invertTrimRanges(int total_frames) {
    if (total_frames <= 0) {
        return;
    }
    if (trims_.empty()) {
        trims_.push_back(TrimRange{0, total_frames - 1});
        return;
    }

    // Merge overlapping/adjacent existing ranges first
    std::vector<TrimRange> merged;
    for (const auto& r : trims_) {
        const int s = std::clamp(r.start_frame, 0, total_frames - 1);
        const int e = std::clamp(r.end_frame, s, total_frames - 1);
        if (!merged.empty() && s <= merged.back().end_frame + 1) {
            merged.back().end_frame = std::max(merged.back().end_frame, e);
        } else {
            merged.push_back(TrimRange{s, e});
        }
    }

    std::vector<TrimRange> inverted;
    int cursor = 0;
    for (const auto& r : merged) {
        if (r.start_frame > cursor) {
            inverted.push_back(TrimRange{cursor, r.start_frame - 1});
        }
        cursor = r.end_frame + 1;
    }
    if (cursor < total_frames) {
        inverted.push_back(TrimRange{cursor, total_frames - 1});
    }
    trims_ = std::move(inverted);
}

std::string BookmarkManager::formatAvsTrimExpression() const {
    if (trims_.empty()) {
        return {};
    }
    std::ostringstream os;
    for (std::size_t i = 0; i < trims_.size(); ++i) {
        if (i > 0) {
            os << " ++ ";
        }
        os << "Trim(" << trims_[i].start_frame << ", " << trims_[i].end_frame << ")";
    }
    return os.str();
}

std::string BookmarkManager::exportQpFile() const {
    std::ostringstream os;
    for (const auto& b : bookmarks_) {
        os << b.frame << " I -1\n";
    }
    return os.str();
}

std::string BookmarkManager::exportOgmChapters(double fps) const {
    const double safe_fps = (fps > 0.0) ? fps : 24.0;
    std::ostringstream os;
    for (std::size_t i = 0; i < bookmarks_.size(); ++i) {
        const double total_sec = static_cast<double>(bookmarks_[i].frame) / safe_fps;
        const auto total_ms = static_cast<long long>(std::llround(total_sec * 1000.0));
        const long long ms = total_ms % 1000;
        const long long sec = (total_ms / 1000) % 60;
        const long long min = (total_ms / 60000) % 60;
        const long long hr = total_ms / 3600000;

        char hdr[64]{};
        std::snprintf(hdr, sizeof(hdr), "CHAPTER%02zu=%02lld:%02lld:%02lld.%03lld\n", i + 1, hr,
                      min, sec, ms);
        os << hdr;

        char name_hdr[32]{};
        std::snprintf(name_hdr, sizeof(name_hdr), "CHAPTER%02zuNAME=", i + 1);
        os << name_hdr
           << (bookmarks_[i].title.empty() ? ("Chapter " + std::to_string(i + 1))
                                           : bookmarks_[i].title)
           << "\n";
    }
    return os.str();
}

std::size_t BookmarkManager::importBookmarksText(std::string_view text) {
    std::size_t added = 0;
    std::size_t pos = 0;
    while (pos < text.size()) {
        const std::size_t nl = text.find('\n', pos);
        std::string_view line =
            (nl == std::string_view::npos) ? text.substr(pos) : text.substr(pos, nl - pos);
        pos = (nl == std::string_view::npos) ? text.size() : nl + 1;

        while (!line.empty() && std::isspace(static_cast<unsigned char>(line.front())) != 0) {
            line.remove_prefix(1);
        }
        while (!line.empty() && std::isspace(static_cast<unsigned char>(line.back())) != 0) {
            line.remove_suffix(1);
        }
        if (line.empty() || line.front() == '#') {
            continue;
        }

        int frame = -1;
        const auto [ptr, ec] = std::from_chars(line.data(), line.data() + line.size(), frame);
        if (ec != std::errc{} || frame < 0) {
            continue;
        }

        std::string_view rest = line.substr(static_cast<std::size_t>(ptr - line.data()));
        while (!rest.empty() &&
               (std::isspace(static_cast<unsigned char>(rest.front())) != 0 || rest.front() == ',')) {
            rest.remove_prefix(1);
        }
        // Ignore QPfile flags like "I -1" or "K"
        std::string title;
        if (!rest.empty() && rest != "I" && rest != "I -1" && rest != "K") {
            title = std::string(rest);
        }
        if (!hasBookmark(frame)) {
            toggleBookmark(frame, std::move(title));
            ++added;
        }
    }
    return added;
}

}  // namespace avsprism::engine
