#include "engine/FrameCache.h"

#include <algorithm>

namespace avsprism::engine {

FrameCache::FrameCache(std::size_t max_bytes) noexcept : max_bytes_(max_bytes) {}

std::shared_ptr<const avs::FrameBuffer> FrameCache::get(std::uint64_t revision, int frame_number) {
    std::scoped_lock lock(mutex_);
    const auto it = index_.find(FrameKey{revision, frame_number});
    if (it == index_.end()) {
        ++misses_;
        return nullptr;
    }
    ++hits_;
    lru_.splice(lru_.begin(), lru_, it->second);
    return it->second->frame;
}

bool FrameCache::contains(std::uint64_t revision, int frame_number) const {
    std::scoped_lock lock(mutex_);
    return index_.contains(FrameKey{revision, frame_number});
}

void FrameCache::put(std::shared_ptr<const avs::FrameBuffer> frame) {
    if (!frame || !frame->isValid()) {
        return;
    }

    const FrameKey key{frame->revision, frame->frame_number};
    const std::size_t bytes = frame->memoryBytes();

    std::scoped_lock lock(mutex_);
    if (const auto it = index_.find(key); it != index_.end()) {
        used_bytes_ -= it->second->bytes;
        it->second->frame = std::move(frame);
        it->second->bytes = bytes;
        used_bytes_ += bytes;
        lru_.splice(lru_.begin(), lru_, it->second);
        evictIfNeededLocked(0);
        return;
    }

    evictIfNeededLocked(bytes);
    lru_.push_front(Entry{key, std::move(frame), bytes});
    index_.emplace(key, lru_.begin());
    used_bytes_ += bytes;
}

void FrameCache::clear() {
    std::scoped_lock lock(mutex_);
    index_.clear();
    lru_.clear();
    used_bytes_ = 0;
}

void FrameCache::purgeExceptRevision(std::uint64_t keep_revision) {
    std::scoped_lock lock(mutex_);
    for (auto it = lru_.begin(); it != lru_.end();) {
        if (it->key.revision != keep_revision) {
            used_bytes_ -= it->bytes;
            index_.erase(it->key);
            it = lru_.erase(it);
        } else {
            ++it;
        }
    }
}

void FrameCache::setMaxBytes(std::size_t max_bytes) {
    std::scoped_lock lock(mutex_);
    max_bytes_ = max_bytes;
    evictIfNeededLocked(0);
}

FrameCacheStats FrameCache::stats() const {
    std::scoped_lock lock(mutex_);
    return FrameCacheStats{
        .hits = hits_,
        .misses = misses_,
        .evictions = evictions_,
        .entry_count = lru_.size(),
        .used_bytes = used_bytes_,
        .max_bytes = max_bytes_,
    };
}

std::vector<FrameRange> FrameCache::cachedRanges(std::uint64_t revision) const {
    std::vector<int> frames;
    {
        std::scoped_lock lock(mutex_);
        frames.reserve(lru_.size());
        for (const auto& entry : lru_) {
            if (entry.key.revision == revision) {
                frames.push_back(entry.key.frame_number);
            }
        }
    }

    if (frames.empty()) {
        return {};
    }

    std::sort(frames.begin(), frames.end());
    std::vector<FrameRange> ranges;
    int start = frames[0];
    int prev = frames[0];
    for (std::size_t i = 1; i < frames.size(); ++i) {
        if (frames[i] == prev + 1) {
            prev = frames[i];
        } else if (frames[i] > prev + 1) {
            ranges.push_back(FrameRange{start, prev});
            start = frames[i];
            prev = frames[i];
        }
    }
    ranges.push_back(FrameRange{start, prev});
    return ranges;
}

void FrameCache::evictIfNeededLocked(std::size_t incoming_bytes) {
    // Always allow the newest frame to reside in cache even if a single 8K frame exceeds budget.
    while (!lru_.empty() && (used_bytes_ + incoming_bytes > max_bytes_)) {
        if (incoming_bytes == 0 && lru_.size() == 1) {
            break;
        }
        const auto tail = std::prev(lru_.end());
        used_bytes_ -= tail->bytes;
        index_.erase(tail->key);
        lru_.erase(tail);
        ++evictions_;
    }
}

}  // namespace avsprism::engine
