#pragma once

#include <avisynth_c_loader.h>

#include <expected>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

namespace avsprism::avs {

struct AvsCapabilities {
    int interface_version = 0;
    int interface_bugfix = 0;
    bool has_v8 = false;
    bool has_v9 = false;
    bool has_v9_1 = false;
    bool has_v9_2 = false;
    bool has_v10 = false;
    bool has_v11 = false;
    bool has_v12 = false;
    bool has_v13 = false;
    bool has_v14 = false;
    bool has_64bit_values = false;
    std::filesystem::path loaded_path;
    std::string version_banner;
};

class AvsLibrary final {
public:
    ~AvsLibrary();

    AvsLibrary(const AvsLibrary&) = delete;
    AvsLibrary& operator=(const AvsLibrary&) = delete;
    AvsLibrary(AvsLibrary&&) = delete;
    AvsLibrary& operator=(AvsLibrary&&) = delete;

    [[nodiscard]] static std::expected<std::shared_ptr<AvsLibrary>, std::string> load(
        std::optional<std::filesystem::path> dll_path = std::nullopt);

    [[nodiscard]] const AVS_Library* raw() const noexcept { return lib_; }
    [[nodiscard]] const AvsCapabilities& capabilities() const noexcept { return caps_; }

    // Thread-safe environment factory; callers release via destroyRawEnvironment().
    [[nodiscard]] std::expected<AVS_ScriptEnvironment*, std::string> createRawEnvironment();
    void destroyRawEnvironment(AVS_ScriptEnvironment* env) noexcept;

    // Serializes AviSynth+ environment creation, plugin autoloading, Eval, and teardown
    // so non-reentrant third-party plugins (.NET/C/CUDA autoloaders) never race across tabs.
    // Frame decoding (AvsClip::getFrame / Prefetch) remains 100% lock-free parallel.
    [[nodiscard]] std::recursive_mutex& lifecycleMutex() const noexcept { return env_mutex_; }

private:
    explicit AvsLibrary(AVS_Library* lib) noexcept : lib_(lib) {}

    AVS_Library* lib_ = nullptr;
    AvsCapabilities caps_;
    mutable std::recursive_mutex env_mutex_;
};

}  // namespace avsprism::avs
