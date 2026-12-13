#include "engine/FrameCache.h"

#include <avisynth_c_loader.h>

#include <catch2/catch_test_macros.hpp>

#include <thread>
#include <vector>

using namespace avsprism::avs;
using namespace avsprism::engine;

namespace {

std::shared_ptr<FrameBuffer> makeDummyFrame(int frame_num, std::uint64_t rev) {
    const auto fmt = describePixelFormat(AVS_CS_YV12);
    return FrameBuffer::allocate(frame_num, 64, 32, fmt, rev);
}

}  // namespace

TEST_CASE("FrameCache enforces LRU eviction and byte budget accurately", "[engine][frame_cache]") {
    auto sample = makeDummyFrame(0, 1);
    const std::size_t one_frame_bytes = sample->memoryBytes();

    FrameCache cache(one_frame_bytes * 3 + 64);
    cache.put(makeDummyFrame(0, 1));
    cache.put(makeDummyFrame(1, 1));
    cache.put(makeDummyFrame(2, 1));
    REQUIRE(cache.stats().entry_count == 3);

    // Touch frame 0 so frame 1 becomes LRU
    REQUIRE(cache.get(1, 0) != nullptr);
    cache.put(makeDummyFrame(3, 1));

    REQUIRE(cache.contains(1, 0));
    REQUIRE_FALSE(cache.contains(1, 1));
    REQUIRE(cache.contains(1, 2));
    REQUIRE(cache.contains(1, 3));
    REQUIRE(cache.stats().evictions == 1);
    REQUIRE(cache.stats().used_bytes <= cache.stats().max_bytes);
}

TEST_CASE("FrameCache computes sorted timeline cachedRanges and purges stale revisions",
          "[engine][frame_cache]") {
    FrameCache cache(64ULL * 1024ULL * 1024ULL);
    for (int f : {10, 12, 11, 0, 1, 2, 20}) {
        cache.put(makeDummyFrame(f, 5));
    }
    cache.put(makeDummyFrame(99, 4));

    const auto ranges = cache.cachedRanges(5);
    REQUIRE(ranges == std::vector<FrameRange>{{0, 2}, {10, 12}, {20, 20}});

    cache.purgeExceptRevision(5);
    REQUIRE_FALSE(cache.contains(4, 99));
    REQUIRE(cache.contains(5, 11));
}

TEST_CASE("FrameCache handles concurrent multi-thread reads and writes safely",
          "[engine][frame_cache]") {
    FrameCache cache(512ULL * 1024ULL);
    std::vector<std::jthread> threads;
    for (int t = 0; t < 4; ++t) {
        threads.emplace_back([&cache, t]() {
            for (int i = 0; i < 150; ++i) {
                const int frame = (t * 37 + i) % 80;
                cache.put(makeDummyFrame(frame, 1));
                (void)cache.get(1, frame);
                if (i % 25 == 0) {
                    (void)cache.cachedRanges(1);
                }
            }
        });
    }
    threads.clear();
    REQUIRE(cache.stats().used_bytes <= cache.stats().max_bytes);
}
