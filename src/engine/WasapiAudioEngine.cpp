#include "engine/WasapiAudioEngine.h"
#include "avs/AvsPixelFormat.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <vector>

#ifdef _WIN32
#include <audioclient.h>
#include <avrt.h>
#include <mmdeviceapi.h>
#include <objbase.h>
#include <windows.h>
#include <wrl/client.h>
#endif

namespace avsprism::engine {

WasapiAudioEngine::WasapiAudioEngine() = default;

WasapiAudioEngine::~WasapiAudioEngine() {
    stop();
}

std::expected<void, std::string> WasapiAudioEngine::start(const AudioStreamSpec& spec,
                                                          std::int64_t start_sample,
                                                          AudioPullCallback pull_cb) {
    stop();
    if (spec.sample_rate <= 0 || spec.channels <= 0 || !pull_cb) {
        return std::unexpected("Invalid audio stream specification");
    }

#ifdef _WIN32
    std::scoped_lock lock(lifecycle_mutex_);
    spec_ = spec;
    pull_cb_ = std::move(pull_cb);
    ring_.clear();

    const std::int64_t clamped_start = std::max<std::int64_t>(0, start_sample);
    producer_sample_.store(clamped_start, std::memory_order_release);
    const double start_sec =
        static_cast<double>(clamped_start) / static_cast<double>(spec_.sample_rate);
    anchor_seconds_.store(start_sec, std::memory_order_release);
    clock_seconds_.store(start_sec, std::memory_order_release);

    // Probe default audio render endpoint mix format cleanly before launching threads
    {
        const HRESULT co_hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        const bool did_init = SUCCEEDED(co_hr);
        Microsoft::WRL::ComPtr<IMMDeviceEnumerator> enumerator;
        Microsoft::WRL::ComPtr<IMMDevice> device;
        Microsoft::WRL::ComPtr<IAudioClient> probe_client;
        bool endpoint_ok = false;
        if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                       IID_PPV_ARGS(&enumerator))) &&
            SUCCEEDED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device)) &&
            SUCCEEDED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                                       reinterpret_cast<void**>(probe_client.GetAddressOf())))) {
            WAVEFORMATEX* mix = nullptr;
            if (SUCCEEDED(probe_client->GetMixFormat(&mix)) && mix != nullptr) {
                device_rate_ = static_cast<int>(mix->nSamplesPerSec);
                device_channels_ = std::max(1, static_cast<int>(mix->nChannels));
                CoTaskMemFree(mix);
                endpoint_ok = true;
            }
        }
        probe_client.Reset();
        device.Reset();
        enumerator.Reset();
        if (did_init) {
            CoUninitialize();
        }
        if (!endpoint_ok) {
            return std::unexpected("No active Windows WASAPI audio output endpoint available");
        }
    }

    running_.store(true, std::memory_order_release);
    producer_thread_ =
        std::jthread([this](std::stop_token st) { producerLoop(std::move(st)); });
    render_thread_ = std::jthread([this](std::stop_token st) { renderLoop(std::move(st)); });
    return {};
#else
    (void)start_sample;
    return std::unexpected("WASAPI audio requires Windows");
#endif
}

void WasapiAudioEngine::stop() {
    std::scoped_lock lock(lifecycle_mutex_);
    running_.store(false, std::memory_order_release);
    if (producer_thread_.joinable()) {
        producer_thread_.request_stop();
        producer_thread_.join();
    }
    if (render_thread_.joinable()) {
        render_thread_.request_stop();
        render_thread_.join();
    }
    ring_.clear();
    clock_seconds_.store(-1.0, std::memory_order_release);
}

void WasapiAudioEngine::seekSamples(std::int64_t sample_position) {
    const std::int64_t clamped = std::max<std::int64_t>(0, sample_position);
    producer_sample_.store(clamped, std::memory_order_release);
    if (spec_.sample_rate > 0) {
        const double sec = static_cast<double>(clamped) / static_cast<double>(spec_.sample_rate);
        anchor_seconds_.store(sec, std::memory_order_release);
        clock_seconds_.store(sec, std::memory_order_release);
    }
    seek_epoch_.fetch_add(1, std::memory_order_acq_rel);
}

void WasapiAudioEngine::setVolume(float linear_gain) noexcept {
    volume_.store(std::clamp(linear_gain, 0.0f, 2.0f), std::memory_order_relaxed);
}

void WasapiAudioEngine::setMuted(bool muted) noexcept {
    muted_.store(muted, std::memory_order_relaxed);
}

void WasapiAudioEngine::setLoopWindow(std::int64_t start_sample, std::int64_t end_sample,
                                      std::int64_t pause_gap_samples) {
    const std::int64_t s = std::max<std::int64_t>(0, start_sample);
    const std::int64_t e = std::max<std::int64_t>(s, end_sample);
    loop_gap_samples_.store(std::max<std::int64_t>(0, pause_gap_samples),
                            std::memory_order_release);
    loop_start_sample_.store(s, std::memory_order_release);
    loop_end_sample_.store(e, std::memory_order_release);
    if (running_.load(std::memory_order_acquire) && e > s) {
        seekSamples(s);
    }
}

void WasapiAudioEngine::clearLoopWindow() noexcept {
    loop_start_sample_.store(-1, std::memory_order_release);
    loop_end_sample_.store(-1, std::memory_order_release);
    loop_gap_samples_.store(0, std::memory_order_release);
}

void WasapiAudioEngine::producerLoop(std::stop_token stop_token) {
    const int bytes_per_sample = std::max(1, avs::audioSampleByteSize(spec_.avs_sample_type));
    const int chunk_frames = std::max(256, spec_.sample_rate / 50);  // ~20 ms chunks
    std::vector<std::uint8_t> raw_buf(
        static_cast<std::size_t>(chunk_frames) * spec_.channels * bytes_per_sample);
    std::vector<float> converted;
    std::int64_t seen_epoch = seek_epoch_.load(std::memory_order_acquire);

    while (!stop_token.stop_requested() && running_.load(std::memory_order_acquire)) {
        const std::int64_t cur_epoch = seek_epoch_.load(std::memory_order_acquire);
        if (cur_epoch != seen_epoch) {
            seen_epoch = cur_epoch;
            ring_.clear();
        }

        const std::size_t target_floats =
            static_cast<std::size_t>(device_rate_ / 6) * device_channels_;  // ~165 ms ahead
        if (ring_.availableRead() >= target_floats) {
            std::this_thread::sleep_for(std::chrono::milliseconds(4));
            continue;
        }

        const std::int64_t ls = loop_start_sample_.load(std::memory_order_acquire);
        const std::int64_t le = loop_end_sample_.load(std::memory_order_acquire);
        const bool looping = (ls >= 0 && le > ls);

        std::int64_t pos = producer_sample_.load(std::memory_order_acquire);
        if (looping && (pos < ls || pos >= le)) {
            pos = ls;
            producer_sample_.store(ls, std::memory_order_release);
        }

        const std::int64_t limit = looping ? le : spec_.total_samples;
        if (limit > 0 && pos >= limit) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            continue;
        }

        const std::int64_t remaining =
            (limit > 0) ? std::min<std::int64_t>(chunk_frames, limit - pos) : chunk_frames;
        if (remaining <= 0 || !pull_cb_(raw_buf.data(), pos, remaining)) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            continue;
        }

        convertAvsAudioToFloat32(raw_buf.data(), static_cast<int>(remaining), spec_.channels,
                                 spec_.avs_sample_type, spec_.sample_rate, device_channels_,
                                 device_rate_, converted);

        std::size_t written = 0;
        while (written < converted.size() && !stop_token.stop_requested() &&
               running_.load(std::memory_order_acquire)) {
            if (seek_epoch_.load(std::memory_order_acquire) != seen_epoch) {
                break;
            }
            const std::size_t n =
                ring_.write(std::span<const float>(converted.data() + written, converted.size() - written));
            written += n;
            if (written < converted.size()) {
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
        }
        if (seek_epoch_.load(std::memory_order_acquire) == seen_epoch) {
            const std::int64_t next_pos = pos + remaining;
            if (looping && next_pos >= le) {
                // Append configurable silence pause between loop iterations for clear cut auditioning
                const std::int64_t gap_src = loop_gap_samples_.load(std::memory_order_acquire);
                if (gap_src > 0 && spec_.sample_rate > 0) {
                    const std::size_t gap_dev_frames = static_cast<std::size_t>(
                        (gap_src * device_rate_) / spec_.sample_rate);
                    const std::size_t total_zeros = gap_dev_frames * static_cast<std::size_t>(device_channels_);
                    std::vector<float> zeros(std::min<std::size_t>(total_zeros, 4096U), 0.0f);
                    std::size_t z_written = 0;
                    while (z_written < total_zeros && !stop_token.stop_requested() &&
                           running_.load(std::memory_order_acquire)) {
                        if (seek_epoch_.load(std::memory_order_acquire) != seen_epoch) {
                            break;
                        }
                        const std::size_t chunk = std::min(zeros.size(), total_zeros - z_written);
                        const std::size_t n = ring_.write(std::span<const float>(zeros.data(), chunk));
                        z_written += n;
                        if (n == 0) {
                            std::this_thread::sleep_for(std::chrono::milliseconds(2));
                        }
                    }
                }
                if (seek_epoch_.load(std::memory_order_acquire) == seen_epoch) {
                    producer_sample_.store(ls, std::memory_order_release);
                }
            } else {
                producer_sample_.store(next_pos, std::memory_order_release);
            }
        }
    }
}

void WasapiAudioEngine::renderLoop(std::stop_token stop_token) {
#ifdef _WIN32
    const HRESULT co_hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool did_init = SUCCEEDED(co_hr);

    DWORD task_idx = 0;
    HANDLE mmcss = AvSetMmThreadCharacteristicsW(L"Pro Audio", &task_idx);

    Microsoft::WRL::ComPtr<IMMDeviceEnumerator> enumerator;
    Microsoft::WRL::ComPtr<IMMDevice> device;
    Microsoft::WRL::ComPtr<IAudioClient3> client3;
    Microsoft::WRL::ComPtr<IAudioRenderClient> render_client;
    Microsoft::WRL::ComPtr<IAudioClock> audio_clock;
    HANDLE evt = CreateEventW(nullptr, FALSE, FALSE, nullptr);

    auto cleanup = [&]() {
        if (client3) {
            client3->Stop();
        }
        if (evt != nullptr) {
            CloseHandle(evt);
            evt = nullptr;
        }
        audio_clock.Reset();
        render_client.Reset();
        client3.Reset();
        device.Reset();
        enumerator.Reset();
        if (mmcss != nullptr) {
            AvRevertMmThreadCharacteristics(mmcss);
        }
        if (did_init) {
            CoUninitialize();
        }
    };

    if (evt == nullptr ||
        FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                IID_PPV_ARGS(&enumerator))) ||
        FAILED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device)) ||
        FAILED(device->Activate(__uuidof(IAudioClient3), CLSCTX_ALL, nullptr,
                                reinterpret_cast<void**>(client3.GetAddressOf())))) {
        cleanup();
        return;
    }

    WAVEFORMATEX* mix = nullptr;
    if (FAILED(client3->GetMixFormat(&mix)) || mix == nullptr) {
        cleanup();
        return;
    }

    // Prefer low-latency Windows 11 IAudioClient3::InitializeSharedAudioStream with fallback
    UINT32 def_period = 0, fund_period = 0, min_period = 0, max_period = 0;
    HRESULT init_hr = E_FAIL;
    if (SUCCEEDED(client3->GetSharedModeEnginePeriod(mix, &def_period, &fund_period, &min_period,
                                                     &max_period)) &&
        def_period > 0) {
        init_hr = client3->InitializeSharedAudioStream(AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
                                                       def_period, mix, nullptr);
    }
    if (FAILED(init_hr)) {
        init_hr = client3->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
                                      300000, 0, mix, nullptr);
    }
    const int ch = std::max(1, static_cast<int>(mix->nChannels));
    CoTaskMemFree(mix);

    UINT32 buffer_frames = 0;
    if (FAILED(init_hr) || FAILED(client3->SetEventHandle(evt)) ||
        FAILED(client3->GetBufferSize(&buffer_frames)) ||
        FAILED(client3->GetService(IID_PPV_ARGS(&render_client))) ||
        FAILED(client3->GetService(IID_PPV_ARGS(&audio_clock)))) {
        cleanup();
        return;
    }

    UINT64 clock_freq = 0;
    (void)audio_clock->GetFrequency(&clock_freq);
    UINT64 clock_base = 0;
    std::int64_t seen_epoch = seek_epoch_.load(std::memory_order_acquire);

    if (FAILED(client3->Start())) {
        cleanup();
        return;
    }

    std::vector<float> scratch(static_cast<std::size_t>(buffer_frames) * ch, 0.0f);
    while (!stop_token.stop_requested() && running_.load(std::memory_order_acquire)) {
        const DWORD wr = WaitForSingleObject(evt, 25);
        if (wr != WAIT_OBJECT_0 && wr != WAIT_TIMEOUT) {
            break;
        }
        if (stop_token.stop_requested() || !running_.load(std::memory_order_acquire)) {
            break;
        }

        const std::int64_t cur_epoch = seek_epoch_.load(std::memory_order_acquire);
        if (cur_epoch != seen_epoch) {
            seen_epoch = cur_epoch;
            UINT64 pos_now = 0;
            if (SUCCEEDED(audio_clock->GetPosition(&pos_now, nullptr))) {
                clock_base = pos_now;
            }
        }

        UINT32 padding = 0;
        if (FAILED(client3->GetCurrentPadding(&padding)) || padding >= buffer_frames) {
            continue;
        }
        const UINT32 to_write = buffer_frames - padding;
        BYTE* dst_bytes = nullptr;
        if (FAILED(render_client->GetBuffer(to_write, &dst_bytes)) || dst_bytes == nullptr) {
            continue;
        }

        const std::size_t floats_needed = static_cast<std::size_t>(to_write) * ch;
        const std::size_t got = ring_.read(std::span<float>(scratch.data(), floats_needed));
        if (got < floats_needed) {
            std::fill(scratch.begin() + static_cast<std::ptrdiff_t>(got),
                      scratch.begin() + static_cast<std::ptrdiff_t>(floats_needed), 0.0f);
        }

        const float gain = muted_.load(std::memory_order_relaxed)
                               ? 0.0f
                               : volume_.load(std::memory_order_relaxed);
        auto* out_f = reinterpret_cast<float*>(dst_bytes);
        for (std::size_t i = 0; i < floats_needed; ++i) {
            out_f[i] = scratch[i] * gain;
        }
        (void)render_client->ReleaseBuffer(to_write, 0);

        if (clock_freq > 0) {
            UINT64 pos_now = 0;
            if (SUCCEEDED(audio_clock->GetPosition(&pos_now, nullptr)) && pos_now >= clock_base) {
                const double elapsed =
                    static_cast<double>(pos_now - clock_base) / static_cast<double>(clock_freq);
                clock_seconds_.store(anchor_seconds_.load(std::memory_order_acquire) + elapsed,
                                     std::memory_order_release);
            }
        }
    }

    cleanup();
#else
    (void)stop_token;
#endif
}

}  // namespace avsprism::engine
