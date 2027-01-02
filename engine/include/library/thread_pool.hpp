#pragma once

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <queue>
#include <stdexcept>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

namespace library {

// Bounded worker thread pool with backpressure and non-blocking load shedding.
// - submit(): blocks when the queue is full (backpressure), returns a future.
// - try_submit(): drops immediately when the queue is full (returns false).
// - shutdown(): idempotent; drains queued tasks before joining worker threads.
class ThreadPool {
 public:
  explicit ThreadPool(std::size_t num_threads,
                      std::size_t max_queue_size = 4096);
  ~ThreadPool();

  ThreadPool(const ThreadPool&) = delete;
  ThreadPool& operator=(const ThreadPool&) = delete;
  ThreadPool(ThreadPool&&) = delete;
  ThreadPool& operator=(ThreadPool&&) = delete;

  template <typename F, typename... Args>
  auto submit(F&& fn, Args&&... args)
      -> std::future<std::invoke_result_t<F, Args...>> {
    using ReturnType = std::invoke_result_t<F, Args...>;

    auto task = std::make_shared<std::packaged_task<ReturnType()>>(
        std::bind(std::forward<F>(fn), std::forward<Args>(args)...));
    std::future<ReturnType> future = task->get_future();

    {
      std::unique_lock<std::mutex> lock(mutex_);
      not_full_.wait(lock, [this]() {
        return stopping_ || tasks_.size() < max_queue_size_;
      });
      if (stopping_) {
        rejected_tasks_.fetch_add(1, std::memory_order_relaxed);
        throw std::runtime_error("ThreadPool is shutting down");
      }
      tasks_.emplace([task]() { (*task)(); });
    }

    not_empty_.notify_one();
    return future;
  }

  // Non-blocking enqueue for fire-and-forget work.
  // Returns false (and increments rejected_tasks) if the queue is full or stopped.
  bool try_submit(std::function<void()> task);

  // Stops accepting new tasks, waits for queued work to drain, and joins workers.
  void shutdown();

  std::size_t worker_count() const noexcept { return workers_.size(); }
  std::size_t max_queue_size() const noexcept { return max_queue_size_; }
  std::size_t pending_tasks() const;
  uint64_t completed_tasks() const noexcept {
    return completed_tasks_.load(std::memory_order_relaxed);
  }
  uint64_t rejected_tasks() const noexcept {
    return rejected_tasks_.load(std::memory_order_relaxed);
  }

 private:
  void worker_loop();

  std::size_t max_queue_size_;
  std::vector<std::thread> workers_;
  std::queue<std::function<void()>> tasks_;

  mutable std::mutex mutex_;
  std::condition_variable not_empty_;
  std::condition_variable not_full_;
  bool stopping_ = false;
  bool joined_ = false;

  std::atomic<uint64_t> completed_tasks_{0};
  std::atomic<uint64_t> rejected_tasks_{0};
};

}  // namespace library
