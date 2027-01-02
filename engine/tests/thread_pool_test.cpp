#include "library/thread_pool.hpp"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <future>
#include <stdexcept>
#include <thread>
#include <vector>

namespace library {
namespace {

TEST(ThreadPoolTest, RejectsInvalidConfiguration) {
  EXPECT_THROW(ThreadPool(0, 16), std::invalid_argument);
  EXPECT_THROW(ThreadPool(2, 0), std::invalid_argument);
}

TEST(ThreadPoolTest, ExecutesSubmittedTasksAndReturnsFutures) {
  ThreadPool pool(4, 64);
  constexpr int kTasks = 100;

  std::vector<std::future<int>> futures;
  futures.reserve(kTasks);
  for (int i = 0; i < kTasks; ++i) {
    futures.push_back(pool.submit([i]() { return i * 2; }));
  }

  int sum = 0;
  for (int i = 0; i < kTasks; ++i) {
    EXPECT_EQ(futures[i].get(), i * 2);
    sum += i;
  }

  EXPECT_EQ(sum, (kTasks * (kTasks - 1)) / 2);
  EXPECT_EQ(pool.completed_tasks(), static_cast<uint64_t>(kTasks));
  EXPECT_EQ(pool.rejected_tasks(), 0u);
}

TEST(ThreadPoolTest, TrySubmitRejectsWhenQueueIsSaturated) {
  ThreadPool pool(1, 1);

  std::promise<void> release_worker;
  std::shared_future<void> gate = release_worker.get_future().share();
  std::promise<void> worker_entered;
  auto entered_future = worker_entered.get_future();

  // Occupy the single worker thread.
  ASSERT_TRUE(pool.try_submit([gate, &worker_entered]() {
    worker_entered.set_value();
    gate.wait();
  }));
  entered_future.wait();

  // Fill the 1-slot queue.
  ASSERT_TRUE(pool.try_submit([]() {}));

  // Queue is full: must reject immediately without blocking.
  EXPECT_FALSE(pool.try_submit([]() {}));
  EXPECT_EQ(pool.rejected_tasks(), 1u);

  release_worker.set_value();
  pool.shutdown();
  EXPECT_EQ(pool.completed_tasks(), 2u);
}

TEST(ThreadPoolTest, ShutdownDrainsQueuedWorkAndRejectsNewTasks) {
  ThreadPool pool(2, 32);
  std::atomic<int> counter{0};

  for (int i = 0; i < 20; ++i) {
    ASSERT_TRUE(pool.try_submit([&counter]() {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
      counter.fetch_add(1, std::memory_order_relaxed);
    }));
  }

  pool.shutdown();
  // Calling shutdown twice must be safe.
  pool.shutdown();

  EXPECT_EQ(counter.load(), 20);
  EXPECT_FALSE(pool.try_submit([]() {}));
  EXPECT_THROW(pool.submit([]() { return 42; }), std::runtime_error);
}

}  // namespace
}  // namespace library
