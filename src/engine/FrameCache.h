#pragma once

#include "avs/FrameBuffer.h"

#include <cstddef>
#include <cstdint>
#include <list>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace avsprism::engine {

struct FrameKey {
    std::uint64_t revision = 0;
    int frame_number = 0;

    bool operator==(const FrameKey&) const noexcept = default;
};

struct FrameKeyHash {
    std::size_t operator()(const FrameKey& k) const noexcept {
        const std::uint64_t h1 = k.revision * 0x9E3779B97F4A7C15ULL;
        const std::uint64_t h2 =
            static_cast<std::uint64_t>(static_cast<std::uint32_t>(k.frame_number));
        return static_cast<std::size_t>(h1 ^ (h2 + 0x9E3779B97F4A7C15ULL + (h1 << 6) + (h1 >> 2)));
    }
};

struct FrameRange {
    int start = 0;
    int end = 0;  // inclusive

    bool operator==(const FrameRange&) const noexcept = default;
};

struct FrameCacheStats {
    std::uint64_t hits = 0;
    std::uint64_t misses = 0;
    std::uint64_t evictions = 0;
    std::size_t entry_count = 0;
    std::size_t used_bytes = 0;
    std::size_t max_bytes = 0;

    [[nodiscard]] double hitRate() const noexcept {
        const auto total = hits + misses;
        return total > 0 ? static_cast<double>(hits) / static_cast<double>(total) : 0.0;
    }
};

class FrameCache final {
public:
    static constexpr std::size_t kDefaultMaxBytes = 1024ULL * 1024ULL * 1024ULL;  // 1 GiB

    explicit FrameCache(std::size_t max_bytes = kDefaultMaxBytes) noexcept;

    [[nodiscard]] std::shared_ptr<const avs::FrameBuffer> get(std::uint64_t revision,
                                                              int frame_number);
    [[nodiscard]] bool contains(std::uint64_t revision, int frame_number) const;

    void put(std::shared_ptr<const avs::FrameBuffer> frame);

    void clear();
    void purgeExceptRevision(std::uint64_t keep_revision);
    void setMaxBytes(std::size_t max_bytes);

    [[nodiscard]] FrameCacheStats stats() const;

    // Returns sorted, coalesced inclusive frame intervals cached for a given revision.
    [[nodiscard]] std::vector<FrameRange> cachedRanges(std::uint64_t revision) const;

private:
    struct Entry {
        FrameKey key;
        std::shared_ptr<const avs::FrameBuffer> frame;
        std::size_t bytes = 0;
    };

    void evictIfNeededLocked(std::size_t incoming_bytes);

    mutable std::mutex mutex_;
    std::size_t max_bytes_ = kDefaultMaxBytes;
    std::size_t used_bytes_ = 0;
    std::uint64_t hits_ = 0;
    std::uint64_t misses_ = 0;
    std::uint64_t evictions_ = 0;

    std::list<Entry> lru_;
    std::unordered_map<FrameKey, std::list<Entry>::iterator, FrameKeyHash> index_;
};

}  // namespace avsprism::engine
