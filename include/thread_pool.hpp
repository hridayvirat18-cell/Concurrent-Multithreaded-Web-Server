#pragma once

#include <condition_variable>
#include <cstddef>
#include <functional>
#include <mutex>
#include <queue>
#include <thread>
#include <vector>

class ThreadPool {
public:
  // Creates N worker threads. Each worker sleeps on a condition_variable
  // and wakes up when there's a task to run.
  explicit ThreadPool(std::size_t thread_count, std::size_t max_queue_size = 4096);
  ThreadPool(const ThreadPool&) = delete;
  ThreadPool& operator=(const ThreadPool&) = delete;

  ~ThreadPool();

  // Returns false if the pool is stopping or the queue is full.
  bool submit(std::function<void()> task);
  // Idempotent: safe to call multiple times.
  void shutdown();

private:
  void worker_loop();

  // Protects queue + stopping flag.
  std::mutex mu_;
  std::condition_variable cv_;
  std::queue<std::function<void()>> q_;
  std::vector<std::thread> workers_;

  // Backpressure: reject tasks when the queue grows too large.
  std::size_t max_queue_size_{4096};
  // When true, workers drain remaining tasks and then exit.
  bool stopping_{false};
};

