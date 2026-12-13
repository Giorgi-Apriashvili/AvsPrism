#include "engine/ThreadPool.h"

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <vector>

using namespace avsprism::engine;

TEST_CASE("ThreadPool executes tasks in parallel and respects move-only captures",
          "[engine][thread_pool]") {
    ThreadPool pool(4);
    REQUIRE(pool.threadCount() == 4);

    std::atomic<int> sum{0};
    std::vector<std::future<int>> futures;
    for (int i = 1; i <= 32; ++i) {
        auto payload = std::make_unique<int>(i);
        futures.push_back(pool.submitFuture(TaskPriority::Normal,
                                            [p = std::move(payload), &sum]() {
                                                sum.fetch_add(*p, std::memory_order_relaxed);
                                                return *p * 2;
                                            }));
    }

    int doubled_sum = 0;
    for (auto& f : futures) {
        doubled_sum += f.get();
    }
    pool.waitIdle();
    REQUIRE(sum.load() == 528);
    REQUIRE(doubled_sum == 1056);
}

TEST_CASE("ThreadPool prioritizes High tasks ahead of queued Low tasks", "[engine][thread_pool]") {
    ThreadPool pool(1);
    std::promise<void> gate_entered;
    std::promise<void> gate_release;
    auto gate_future = gate_release.get_future().share();

    pool.submit(TaskPriority::High, [&gate_entered, gate_future](std::stop_token) {
        gate_entered.set_value();
        gate_future.wait();
    });
    gate_entered.get_future().wait();

    std::mutex order_mutex;
    std::vector<int> order;

    pool.submit(TaskPriority::Low, [&](std::stop_token) {
        std::scoped_lock lk(order_mutex);
        order.push_back(1);
    });
    pool.submit(TaskPriority::Normal, [&](std::stop_token) {
        std::scoped_lock lk(order_mutex);
        order.push_back(2);
    });
    pool.submit(TaskPriority::High, [&](std::stop_token) {
        std::scoped_lock lk(order_mutex);
        order.push_back(3);
    });

    gate_release.set_value();
    pool.waitIdle();

    REQUIRE(order == std::vector<int>{3, 2, 1});
}

TEST_CASE("ThreadPool shutdown signals stop_token and cancels queued tasks",
          "[engine][thread_pool]") {
    ThreadPool pool(1);
    std::atomic<bool> saw_stop{false};
    std::promise<void> started;

    pool.submit(TaskPriority::High, [&](std::stop_token st) {
        started.set_value();
        while (!st.stop_requested()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        saw_stop.store(true);
    });
    started.get_future().wait();

    std::atomic<int> unstarted_ran{0};
    for (int i = 0; i < 10; ++i) {
        pool.submit(TaskPriority::Low, [&](std::stop_token) { ++unstarted_ran; });
    }

    pool.shutdown();
    REQUIRE(saw_stop.load());
    REQUIRE(unstarted_ran.load() == 0);
}
