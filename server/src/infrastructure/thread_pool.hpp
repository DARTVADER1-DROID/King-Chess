#pragma once
// Bounded worker pool for CPU-heavy jobs (password hashing). Jobs run off the event loop.
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

#include "application/account_ports.hpp"

namespace kc {

class ThreadPool final : public IWorkQueue {
 public:
  ThreadPool(size_t threads, size_t maxQueue);
  ~ThreadPool() override;
  bool submit(std::function<void()> job) override;

 private:
  void work();
  std::mutex mu_;
  std::condition_variable cv_;
  std::deque<std::function<void()>> jobs_;
  std::vector<std::thread> threads_;
  size_t maxQueue_;
  bool stop_ = false;
};

}  // namespace kc
