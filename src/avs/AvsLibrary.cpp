#include "avs/AvsLibrary.h"
#include "avs/AvsSehGuard.h"

#include <format>

#ifdef _WIN32
#include <windows.h>
#endif

namespace avsprism::avs {

namespace {

std::filesystem::path resolveLoadedModulePath(void* handle) {
#ifdef _WIN32
    if (handle == nullptr) {
        return {};
    }
    std::wstring buf(32768, L'\0');
    const DWORD len =
        GetModuleFileNameW(static_cast<HMODULE>(handle), buf.data(), static_cast<DWORD>(buf.size()));
    if (len == 0 || len >= buf.size()) {
        return {};
    }
    buf.resize(len);
    return std::filesystem::path(buf);
#else
    (void)handle;
    return {};
#endif
}

std::string queryVersionBanner(const AVS_Library* lib, AVS_ScriptEnvironment* env) {
    if (lib == nullptr || env == nullptr || lib->avs_invoke == nullptr ||
        lib->avs_release_value == nullptr) {
        return {};
    }
    const AVS_Value empty_args = avs_new_value_array(nullptr, 0);
    AVS_Value result = lib->avs_invoke(env, "VersionString", empty_args, nullptr);
    std::string banner;
    if (avs_is_string(result)) {
        if (const char* s = avs_as_string(result); s != nullptr) {
            banner = s;
        }
    }
    lib->avs_release_value(result);
    return banner;
}

}  // namespace

AvsLibrary::~AvsLibrary() {
    if (lib_ != nullptr) {
        avs_free_library(lib_);
        lib_ = nullptr;
    }
}

std::expected<std::shared_ptr<AvsLibrary>, std::string> AvsLibrary::load(
    std::optional<std::filesystem::path> dll_path) {
    std::string utf8_path;
    const char* raw_path = nullptr;
    if (dll_path.has_value() && !dll_path->empty()) {
        const auto u8 = dll_path->u8string();
        utf8_path.assign(reinterpret_cast<const char*>(u8.data()), u8.size());
        raw_path = utf8_path.c_str();
    }

    AVS_Library* raw_lib = avs_load_library(raw_path);
    if (raw_lib == nullptr) {
        if (raw_path != nullptr) {
            return std::unexpected(
                std::format("Failed to load AviSynth library from '{}'", utf8_path));
        }
        return std::unexpected(
            "Failed to load system AviSynth.dll. Ensure AviSynth+ 64-bit is installed.");
    }

    auto instance = std::shared_ptr<AvsLibrary>(new AvsLibrary(raw_lib));
    instance->caps_.loaded_path = resolveLoadedModulePath(raw_lib->handle);

    // Probe capabilities immediately so caps_ is immutable for all subsequent readers.
    auto probe_env = instance->createRawEnvironment();
    if (!probe_env.has_value()) {
        return std::unexpected(
            std::format("Loaded AviSynth DLL '{}' but failed to initialize script environment: {}",
                        instance->caps_.loaded_path.string(), probe_env.error()));
    }

    instance->caps_.interface_version = raw_lib->interface_version;
    instance->caps_.interface_bugfix = raw_lib->interface_bugfix;
    instance->caps_.has_v8 = raw_lib->has_at_least_v8 != 0;
    instance->caps_.has_v9 = raw_lib->has_at_least_v9 != 0;
    instance->caps_.has_v9_1 = raw_lib->has_at_least_v9_1 != 0;
    instance->caps_.has_v9_2 = raw_lib->has_at_least_v9_2 != 0;
    instance->caps_.has_v10 = raw_lib->has_at_least_v10 != 0;
    instance->caps_.has_v11 = raw_lib->has_at_least_v11 != 0;
    instance->caps_.has_v12 = raw_lib->has_at_least_v12 != 0;
    instance->caps_.has_v13 = raw_lib->has_at_least_v13 != 0;
    instance->caps_.has_v14 = raw_lib->has_at_least_v14 != 0;
    instance->caps_.has_64bit_values = raw_lib->has_64bit_values != 0;
    instance->caps_.version_banner = queryVersionBanner(raw_lib, *probe_env);

    instance->destroyRawEnvironment(*probe_env);
    return instance;
}

std::expected<AVS_ScriptEnvironment*, std::string> AvsLibrary::createRawEnvironment() {
    std::scoped_lock lock(env_mutex_);
    if (lib_ == nullptr || lib_->avs_create_script_environment == nullptr) {
        return std::unexpected("AviSynth library missing avs_create_script_environment");
    }

    auto guarded = sehInvoke([this]() -> AVS_ScriptEnvironment* {
        return avs_library_create_script_environment(lib_);
    });
    if (!guarded.has_value()) {
        return std::unexpected(guarded.error());
    }
    if (*guarded == nullptr) {
        return std::unexpected("avs_library_create_script_environment returned null");
    }
    return *guarded;
}

void AvsLibrary::destroyRawEnvironment(AVS_ScriptEnvironment* env) noexcept {
    if (env == nullptr || lib_ == nullptr || lib_->avs_delete_script_environment == nullptr) {
        return;
    }
    std::scoped_lock lock(env_mutex_);
    (void)sehInvoke([this, env]() { lib_->avs_delete_script_environment(env); });
}

}  // namespace avsprism::avs
