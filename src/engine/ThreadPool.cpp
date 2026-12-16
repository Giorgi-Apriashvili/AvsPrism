#include "engine/ThreadPool.h"

#include <algorithm>

namespace avsprism::engine {

ThreadPool::ThreadPool(std::size_t thread_count) {
    if (thread_count == 0) {
        const unsigned hw = std::thread::hardware_concurrency();
        thread_count = std::clamp<std::size_t>(hw > 0 ? hw : 4, 2, 16);
    }
    workers_.reserve(thread_count);
    for (std::size_t i = 0; i < thread_count; ++i) {
        workers_.emplace_back([this](std::stop_token st) { workerLoop(std::move(st)); });
    }
}

ThreadPool::~ThreadPool() {
    shutdown();
}

void ThreadPool::submit(TaskPriority priority, Task task) {
    if (!task) {
        return;
    }
    const auto idx = static_cast<std::size_t>(priority);
    {
        std::scoped_lock lock(mutex_);
        if (stopping_) {
            return;
        }
        queues_[idx < 3 ? idx : 1].push_back(std::move(task));
    }
    cv_.notify_one();
}

void ThreadPool::requestStop() noexcept {
    {
        std::scoped_lock lock(mutex_);
        if (!stopping_) {
            stopping_ = true;
            for (auto& q : queues_) {
                q.clear();
            }
        }
    }
    for (auto& w : workers_) {
        w.request_stop();
    }
    cv_.notify_all();
}

bool ThreadPool::shutdownAndWait(std::chrono::milliseconds timeout) {
    requestStop();
    {
        std::unique_lock lock(mutex_);
        const std::size_t total = workers_.size();
        if (!idle_cv_.wait_for(lock, timeout,
                               [this, total]() { return exited_workers_ >= total; })) {
            return false;
        }
    }
    workers_.clear();
    return true;
}

void ThreadPool::shutdown() {
    requestStop();
    workers_.clear();
}

void ThreadPool::waitIdle() {
    std::unique_lock lock(mutex_);
    idle_cv_.wait(lock, [this]() {
        return active_tasks_ == 0 && queues_[0].empty() && queues_[1].empty() && queues_[2].empty();
    });
}

std::size_t ThreadPool::pendingCount() const noexcept {
    std::scoped_lock lock(mutex_);
    return queues_[0].size() + queues_[1].size() + queues_[2].size();
}

bool ThreadPool::popNextTaskLocked(Task& out_task) noexcept {
    for (auto& q : queues_) {
        if (!q.empty()) {
            out_task = std::move(q.front());
            q.pop_front();
            return true;
        }
    }
    return false;
}

void ThreadPool::workerLoop(std::stop_token stop_token) {
    while (true) {
        Task task;
        {
            std::unique_lock lock(mutex_);
            cv_.wait(lock, [this, &stop_token]() {
                return stopping_ || stop_token.stop_requested() || !queues_[0].empty() ||
                       !queues_[1].empty() || !queues_[2].empty();
            });
            if (stopping_ || stop_token.stop_requested()) {
                break;
            }
            if (!popNextTaskLocked(task)) {
                continue;
            }
            ++active_tasks_;
        }

        if (task) {
            task(stop_token);
        }

        {
            std::scoped_lock lock(mutex_);
            --active_tasks_;
            if (active_tasks_ == 0 && queues_[0].empty() && queues_[1].empty() &&
                queues_[2].empty()) {
                idle_cv_.notify_all();
            }
        }
    }

    {
        std::scoped_lock lock(mutex_);
        ++exited_workers_;
        idle_cv_.notify_all();
    }
}

}  // namespace avsprism::engine
