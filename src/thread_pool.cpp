#include "thread_pool.hpp"

#include <utility>

ThreadPool::ThreadPool(std::size_t thread_count, std::size_t max_queue_size)
    : max_queue_size_(max_queue_size) {
  if (thread_count == 0) thread_count = 1;
  workers_.reserve(thread_count);
  for (std::size_t i = 0; i < thread_count; ++i) {
    workers_.emplace_back([this] { worker_loop(); });
  }
}

ThreadPool::~ThreadPool() { shutdown(); }

bool ThreadPool::submit(std::function<void()> task) {
  std::unique_lock<std::mutex> lk(mu_);
  if (stopping_) return false;
  if (q_.size() >= max_queue_size_) return false;
  // Push work first, then wake one worker.
  q_.push(std::move(task));
  cv_.notify_one();
  return true;
}

void ThreadPool::shutdown() {
  {
    std::unique_lock<std::mutex> lk(mu_);
    if (stopping_) return;
    stopping_ = true;
  }
  // Wake all workers so they can observe stopping_ and exit.
  cv_.notify_all();
  for (auto& t : workers_) {
    if (t.joinable()) t.join();
  }
  workers_.clear();
}

void ThreadPool::worker_loop() {
  for (;;) {
    std::function<void()> task;
    {
      std::unique_lock<std::mutex> lk(mu_);
      cv_.wait(lk, [this] { return stopping_ || !q_.empty(); });
      // If shutdown was requested and there's no work left, exit.
      if (stopping_ && q_.empty()) return;
      task = std::move(q_.front());
      q_.pop();
    }
    // Run outside the lock so other workers can make progress.
    task();
  }
}

