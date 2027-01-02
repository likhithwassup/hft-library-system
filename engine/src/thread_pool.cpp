#include "library/thread_pool.hpp"

namespace library {

ThreadPool::ThreadPool(std::size_t num_threads, std::size_t max_queue_size)
    : max_queue_size_(max_queue_size) {
  if (num_threads == 0) {
    throw std::invalid_argument("ThreadPool requires at least 1 worker thread");
  }
  if (max_queue_size_ == 0) {
    throw std::invalid_argument("ThreadPool max_queue_size must be > 0");
  }

  workers_.reserve(num_threads);
  for (std::size_t i = 0; i < num_threads; ++i) {
    workers_.emplace_back([this]() { worker_loop(); });
  }
}

ThreadPool::~ThreadPool() { shutdown(); }

bool ThreadPool::try_submit(std::function<void()> task) {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (stopping_ || tasks_.size() >= max_queue_size_) {
      rejected_tasks_.fetch_add(1, std::memory_order_relaxed);
      return false;
    }
    tasks_.push(std::move(task));
  }
  not_empty_.notify_one();
  return true;
}

void ThreadPool::shutdown() {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (joined_) {
      return;
    }
    stopping_ = true;
  }

  not_empty_.notify_all();
  not_full_.notify_all();

  for (auto& worker : workers_) {
    if (worker.joinable()) {
      worker.join();
    }
  }

  std::lock_guard<std::mutex> lock(mutex_);
  joined_ = true;
}

std::size_t ThreadPool::pending_tasks() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return tasks_.size();
}

void ThreadPool::worker_loop() {
  for (;;) {
    std::function<void()> task;
    {
      std::unique_lock<std::mutex> lock(mutex_);
      not_empty_.wait(lock, [this]() { return stopping_ || !tasks_.empty(); });
      if (stopping_ && tasks_.empty()) {
        return;
      }
      task = std::move(tasks_.front());
      tasks_.pop();
    }
    // Wake a producer blocked on backpressure before running the task.
    not_full_.notify_one();
    task();
    completed_tasks_.fetch_add(1, std::memory_order_relaxed);
  }
}

}  // namespace library
