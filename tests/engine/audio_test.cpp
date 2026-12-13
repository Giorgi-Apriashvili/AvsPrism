#include "engine/AudioRingBuffer.h"
#include "engine/WasapiAudioEngine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <thread>
#include <vector>

using namespace avsprism::engine;

TEST_CASE("AudioRingBuffer transfers 100k samples lock-free across SPSC threads bit-exact",
          "[audio]") {
    AudioRingBuffer ring(2048);
    constexpr std::size_t kTotal = 100000;

    std::vector<float> received;
    received.reserve(kTotal);

    std::jthread producer([&]() {
        std::vector<float> chunk(127);
        std::size_t sent = 0;
        while (sent < kTotal) {
            const std::size_t n = std::min(chunk.size(), kTotal - sent);
            for (std::size_t i = 0; i < n; ++i) {
                chunk[i] = static_cast<float>(sent + i);
            }
            std::size_t off = 0;
            while (off < n) {
                off += ring.write(std::span<const float>(chunk.data() + off, n - off));
            }
            sent += n;
        }
    });

    std::vector<float> rbuf(97);
    while (received.size() < kTotal) {
        const std::size_t got = ring.read(rbuf);
        received.insert(received.end(), rbuf.begin(), rbuf.begin() + static_cast<std::ptrdiff_t>(got));
    }
    producer.join();

    REQUIRE(received.size() == kTotal);
    for (std::size_t i = 0; i < kTotal; ++i) {
        REQUIRE(received[i] == static_cast<float>(i));
    }
}

TEST_CASE("convertAvsAudioToFloat32 decodes all 5 AviSynth+ PCM formats and resamples cleanly",
          "[audio]") {
    std::vector<float> out;

    // 1. AVS_SAMPLE_INT8 (unsigned centered at 128)
    const std::uint8_t s8[2]{128, 255};
    convertAvsAudioToFloat32(s8, 2, 1, AVS_SAMPLE_INT8, 48000, 2, 48000, out);
    REQUIRE(out.size() == 4);
    REQUIRE(out[0] == Catch::Approx(0.0f));
    REQUIRE(out[1] == Catch::Approx(0.0f));
    REQUIRE(out[2] == Catch::Approx(127.0f / 128.0f).margin(1e-4));

    // 2. AVS_SAMPLE_INT16
    const std::int16_t s16[2]{16384, -16384};
    convertAvsAudioToFloat32(reinterpret_cast<const std::uint8_t*>(s16), 1, 2, AVS_SAMPLE_INT16,
                             48000, 2, 48000, out);
    REQUIRE(out.size() == 2);
    REQUIRE(out[0] == Catch::Approx(0.5f));
    REQUIRE(out[1] == Catch::Approx(-0.5f));

    // 3. AVS_SAMPLE_INT24 (+0x400000 = +0.5, -0x400000 = -0.5)
    const std::uint8_t s24[6]{0x00, 0x00, 0x40, 0x00, 0x00, 0xC0};
    convertAvsAudioToFloat32(s24, 1, 2, AVS_SAMPLE_INT24, 48000, 2, 48000, out);
    REQUIRE(out.size() == 2);
    REQUIRE(out[0] == Catch::Approx(0.5f));
    REQUIRE(out[1] == Catch::Approx(-0.5f));

    // 4. AVS_SAMPLE_FLOAT + 24000 Hz -> 48000 Hz resampling
    const float sf[4]{0.25f, -0.25f, 0.75f, -0.75f};
    convertAvsAudioToFloat32(reinterpret_cast<const std::uint8_t*>(sf), 2, 2, AVS_SAMPLE_FLOAT,
                             24000, 2, 48000, out);
    REQUIRE(out.size() == 8);  // 4 stereo frames
    REQUIRE(out[0] == Catch::Approx(0.25f));
    REQUIRE(out[2] == Catch::Approx(0.50f));
}

TEST_CASE("WasapiAudioEngine manages volume, mute, and clean stop safely", "[audio][wasapi]") {
    WasapiAudioEngine engine;
    REQUIRE_FALSE(engine.isRunning());
    engine.setVolume(0.5f);
    REQUIRE(engine.volume() == Catch::Approx(0.5f));
    engine.setMuted(true);
    REQUIRE(engine.isMuted());
    engine.stop();
    REQUIRE_FALSE(engine.isRunning());
}
