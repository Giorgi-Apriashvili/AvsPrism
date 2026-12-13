#pragma once

#include "avs/AvsError.h"
#include "avs/AvsLibrary.h"

#include <expected>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace avsprism::avs {

class AvsClip;

enum class EvalValueKind : std::uint8_t {
    Void = 0,
    Clip,
    Bool,
    Int,
    Float,
    String,
    Array,
    Function,
};

struct EvalResult {
    EvalValueKind kind = EvalValueKind::Void;
    std::unique_ptr<AvsClip> clip;
    bool bool_value = false;
    std::int64_t int_value = 0;
    double float_value = 0.0;
    std::string string_value;
    std::string display_value;
};

class AvsEnvironment final : public std::enable_shared_from_this<AvsEnvironment> {
public:
    ~AvsEnvironment();

    AvsEnvironment(const AvsEnvironment&) = delete;
    AvsEnvironment& operator=(const AvsEnvironment&) = delete;
    AvsEnvironment(AvsEnvironment&&) = delete;
    AvsEnvironment& operator=(AvsEnvironment&&) = delete;

    [[nodiscard]] static std::expected<std::shared_ptr<AvsEnvironment>, ScriptError> create(
        std::shared_ptr<AvsLibrary> library);

    [[nodiscard]] const std::shared_ptr<AvsLibrary>& library() const noexcept { return library_; }
    [[nodiscard]] const AVS_Library* api() const noexcept { return library_->raw(); }
    [[nodiscard]] AVS_ScriptEnvironment* raw() const noexcept { return env_; }

    [[nodiscard]] std::expected<void, ScriptError> setWorkingDir(
        const std::filesystem::path& directory);
    [[nodiscard]] std::expected<void, ScriptError> addAutoloadDir(
        const std::filesystem::path& directory, bool to_front = false);
    int setMemoryMax(int megabytes) noexcept;

    [[nodiscard]] std::optional<std::string> getVarString(std::string_view name) const;
    [[nodiscard]] std::vector<std::string> listAutoloadDirs() const;
    [[nodiscard]] bool functionExists(std::string_view name) const noexcept;

    [[nodiscard]] std::expected<EvalResult, ScriptError> evalScript(
        std::string_view script_utf8, const std::filesystem::path& script_path = {});
    [[nodiscard]] std::expected<std::unique_ptr<AvsClip>, ScriptError> evalClip(
        std::string_view script_utf8, const std::filesystem::path& script_path = {});

    [[nodiscard]] std::expected<std::string, ScriptError> dumpFilterGraph(const AvsClip& clip,
                                                                          int mode = 0);

private:
    AvsEnvironment(std::shared_ptr<AvsLibrary> library, AVS_ScriptEnvironment* env) noexcept
        : library_(std::move(library)), env_(env) {}

    void setScriptPathVars(const std::filesystem::path& script_path);

    std::shared_ptr<AvsLibrary> library_;
    AVS_ScriptEnvironment* env_ = nullptr;
};

}  // namespace avsprism::avs
