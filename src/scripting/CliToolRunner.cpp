#include "scripting/CliToolRunner.h"

#include <cstdio>
#include <utility>

#ifdef _WIN32
#include <windows.h>
#endif

namespace avsprism::scripting {

namespace {

void replaceAll(std::string& target, std::string_view from, std::string_view to) {
    if (from.empty()) {
        return;
    }
    std::size_t pos = 0;
    while ((pos = target.find(from, pos)) != std::string::npos) {
        target.replace(pos, from.size(), to);
        pos += to.size();
    }
}

std::string pathToUtf8(const std::filesystem::path& p) {
    const auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

#ifdef _WIN32
std::wstring utf8ToWide(std::string_view s) {
    if (s.empty()) {
        return {};
    }
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) {
        return {};
    }
    std::wstring out(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}
#endif

}  // namespace

std::vector<CliToolPreset> defaultCliToolPresets() {
    return {
        {"FFmpeg x264 (CRF 18)",
         "ffmpeg -y -i \"{script}\" -c:v libx264 -crf 18 -preset slow -c:a aac \"{dir}\\{stem}_x264.mp4\""},
        {"FFmpeg x265 10-bit (CRF 18)",
         "ffmpeg -y -i \"{script}\" -c:v libx265 -pix_fmt yuv420p10le -crf 18 -preset slow -c:a aac \"{dir}\\{stem}_x265.mkv\""},
        {"FFmpeg FFV1 Lossless",
         "ffmpeg -y -i \"{script}\" -c:v ffv1 -level 3 -c:a flac \"{dir}\\{stem}_lossless.mkv\""},
        {"FFmpeg SVT-AV1 10-bit",
         "ffmpeg -y -i \"{script}\" -c:v libsvtav1 -pix_fmt yuv420p10le -crf 24 -preset 5 \"{dir}\\{stem}_av1.mkv\""},
        {"AviSynth+ Benchmark (FFmpeg Null)",
         "ffmpeg -i \"{script}\" -f null -"},
    };
}

std::string expandCliCommandTemplate(std::string_view tmpl, const CliToolVariables& vars) {
    std::string out(tmpl);
    char fps_buf[32]{};
    std::snprintf(fps_buf, sizeof(fps_buf), "%.3f", vars.fps);

    replaceAll(out, "{script}", pathToUtf8(vars.script_path));
    replaceAll(out, "{dir}", pathToUtf8(vars.script_path.parent_path()));
    replaceAll(out, "{stem}", pathToUtf8(vars.script_path.stem()));
    replaceAll(out, "{width}", std::to_string(vars.width));
    replaceAll(out, "{height}", std::to_string(vars.height));
    replaceAll(out, "{frames}", std::to_string(vars.num_frames));
    replaceAll(out, "{fps}", fps_buf);
    return out;
}

CliToolRunner::~CliToolRunner() {
    cancel();
    wait();
}

std::expected<void, std::string> CliToolRunner::start(std::string_view command_line_utf8,
                                                      const std::filesystem::path& working_dir,
                                                      OutputCallback on_output,
                                                      FinishedCallback on_finished) {
    if (command_line_utf8.empty()) {
        return std::unexpected("Command line is empty");
    }
    if (isRunning()) {
        return std::unexpected("A CLI tool is already running");
    }
    wait();

#ifdef _WIN32
    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    HANDLE read_pipe = nullptr;
    HANDLE write_pipe = nullptr;
    if (!CreatePipe(&read_pipe, &write_pipe, &sa, 0)) {
        return std::unexpected("CreatePipe failed");
    }
    SetHandleInformation(read_pipe, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = write_pipe;
    si.hStdError = write_pipe;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);

    PROCESS_INFORMATION pi{};
    std::wstring cmd = utf8ToWide(command_line_utf8);
    std::wstring cwd = working_dir.empty() ? std::wstring{} : working_dir.wstring();

    const BOOL ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
                                   nullptr, cwd.empty() ? nullptr : cwd.c_str(), &si, &pi);
    CloseHandle(write_pipe);
    if (!ok) {
        CloseHandle(read_pipe);
        return std::unexpected("CreateProcessW failed (check executable path in PATH)");
    }

    CloseHandle(pi.hThread);
    {
        std::scoped_lock lock(proc_mutex_);
        process_handle_ = pi.hProcess;
    }
    cancelled_.store(false, std::memory_order_release);
    running_.store(true, std::memory_order_release);

    worker_ = std::jthread([this, read_pipe, proc = pi.hProcess, out_cb = std::move(on_output),
                            fin_cb = std::move(on_finished)](std::stop_token) {
        char buf[1024];
        DWORD bytes_read = 0;
        while (ReadFile(read_pipe, buf, sizeof(buf), &bytes_read, nullptr) && bytes_read > 0) {
            if (out_cb) {
                out_cb(std::string_view(buf, bytes_read));
            }
        }
        CloseHandle(read_pipe);

        WaitForSingleObject(proc, INFINITE);
        DWORD exit_code = 0;
        GetExitCodeProcess(proc, &exit_code);
        {
            std::scoped_lock lock(proc_mutex_);
            CloseHandle(proc);
            process_handle_ = nullptr;
        }
        const bool was_cancelled = cancelled_.load(std::memory_order_acquire);
        running_.store(false, std::memory_order_release);
        if (fin_cb) {
            fin_cb(static_cast<int>(exit_code), was_cancelled);
        }
    });
    return {};
#else
    (void)working_dir;
    (void)on_output;
    (void)on_finished;
    return std::unexpected("CliToolRunner requires Windows");
#endif
}

void CliToolRunner::cancel() {
#ifdef _WIN32
    cancelled_.store(true, std::memory_order_release);
    std::scoped_lock lock(proc_mutex_);
    if (process_handle_ != nullptr) {
        TerminateProcess(static_cast<HANDLE>(process_handle_), 1);
    }
#endif
}

void CliToolRunner::wait() {
    if (worker_.joinable()) {
        worker_.join();
    }
}

}  // namespace avsprism::scripting
