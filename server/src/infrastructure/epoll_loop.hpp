#pragma once
#include <atomic>
#include <map>
#include <mutex>
#include <unordered_map>
#include <vector>

#include "application/ports.hpp"

namespace kc {

// epoll-based single-threaded reactor with a timer heap and a thread-safe post queue.
class EpollLoop final : public IIoLoop {
 public:
  EpollLoop();
  ~EpollLoop() override;
  EpollLoop(const EpollLoop&) = delete;
  EpollLoop& operator=(const EpollLoop&) = delete;

  void run();                 // returns after stop()
  void runFor(int64_t ms);    // test helper: run until the deadline or stop()
  void stop();                // thread-safe

  void post(std::function<void()> fn) override;
  TimerId setTimer(int64_t delayMs, std::function<void()> fn) override;
  void cancelTimer(TimerId id) override;
  bool watchFd(int fd, uint32_t events, FdCallback cb) override;
  bool modifyFd(int fd, uint32_t events) override;
  void unwatchFd(int fd) override;
  int64_t nowMs() const override;

 private:
  void iterate(int timeoutMs);
  void runDueTimers();
  void drainPosted();

  int epfd_ = -1;
  int wakefd_ = -1;
  std::atomic<bool> stop_{false};
  std::mutex postMu_;
  std::vector<std::function<void()>> posted_;
  std::unordered_map<int, FdCallback> fds_;
  std::multimap<int64_t, TimerId> timerOrder_;
  std::unordered_map<TimerId, std::pair<int64_t, std::function<void()>>> timers_;
  TimerId nextTimer_ = 1;
};

}  // namespace kc
