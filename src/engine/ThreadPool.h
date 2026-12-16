#pragma once

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <future>
#include <mutex>
#include <stop_token>
#include <thread>
#include <type_traits>
#include <vector>

namespace avsprism::engine {

enum class TaskPriority : std::uint8_t {
    High = 0,
    Normal = 1,
    Low = 2,
};

class ThreadPool final {
public:
    using Task = std::move_only_function<void(std::stop_token)>;

    explicit ThreadPool(std::size_t thread_count = 0);
    ~ThreadPool();

    ThreadPool(const ThreadPool&) = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;
    ThreadPool(ThreadPool&&) = delete;
    ThreadPool& operator=(ThreadPool&&) = delete;

    void submit(TaskPriority priority, Task task);

    template <typename Fn>
        requires std::is_invocable_v<Fn>
    auto submitFuture(TaskPriority priority, Fn&& fn) -> std::future<std::invoke_result_t<Fn>> {
        using Result = std::invoke_result_t<Fn>;
        std::promise<Result> promise;
        auto future = promise.get_future();

        submit(priority, [p = std::move(promise), f = std::forward<Fn>(fn)](
                             std::stop_token) mutable {
            try {
                if constexpr (std::is_void_v<Result>) {
                    f();
                    p.set_value();
                } else {
                    p.set_value(f());
                }
            } catch (...) {
                p.set_exception(std::current_exception());
            }
        });

        return future;
    }

    // Signals all workers to stop and drops queued unstarted tasks without blocking.
    void requestStop() noexcept;

    // Requests stop and waits up to `timeout` for all pool threads to exit cleanly.
    // Returns true if all workers exited and were joined; false if a task remained blocked.
    [[nodiscard]] bool shutdownAndWait(std::chrono::milliseconds timeout);

    // Requests stop on all workers, drops queued unstarted tasks, and joins threads.
    void shutdown();

    // Waits until all currently queued and active tasks have completed.
    void waitIdle();

    [[nodiscard]] std::size_t threadCount() const noexcept { return workers_.size(); }
    [[nodiscard]] std::size_t pendingCount() const noexcept;

private:
    void workerLoop(std::stop_token stop_token);
    bool popNextTaskLocked(Task& out_task) noexcept;

    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::condition_variable idle_cv_;
    std::deque<Task> queues_[3];
    std::size_t active_tasks_ = 0;
    std::size_t exited_workers_ = 0;
    bool stopping_ = false;
    std::vector<std::jthread> workers_;
};

}  // namespace avsprism::engine
