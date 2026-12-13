#pragma once

#include <atomic>
#include <expected>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace avsprism::scripting {

struct CliToolVariables {
    std::filesystem::path script_path;
    int width = 0;
    int height = 0;
    int num_frames = 0;
    double fps = 0.0;
};

struct CliToolPreset {
    std::string name;
    std::string command_template;
};

[[nodiscard]] std::vector<CliToolPreset> defaultCliToolPresets();
[[nodiscard]] std::string expandCliCommandTemplate(std::string_view tmpl,
                                                   const CliToolVariables& vars);

class CliToolRunner final {
public:
    using OutputCallback = std::function<void(std::string_view chunk)>;
    using FinishedCallback = std::function<void(int exit_code, bool cancelled)>;

    CliToolRunner() = default;
    ~CliToolRunner();

    CliToolRunner(const CliToolRunner&) = delete;
    CliToolRunner& operator=(const CliToolRunner&) = delete;

    [[nodiscard]] std::expected<void, std::string> start(
        std::string_view command_line_utf8, const std::filesystem::path& working_dir,
        OutputCallback on_output, FinishedCallback on_finished);

    void cancel();
    void wait();

    [[nodiscard]] bool isRunning() const noexcept {
        return running_.load(std::memory_order_acquire);
    }

private:
    std::atomic<bool> running_{false};
    std::atomic<bool> cancelled_{false};
    std::mutex proc_mutex_;
    void* process_handle_ = nullptr;
    std::jthread worker_;
};

}  // namespace avsprism::scripting
