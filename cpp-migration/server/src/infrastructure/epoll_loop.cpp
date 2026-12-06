#include "infrastructure/epoll_loop.hpp"

#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <stdexcept>

namespace kc {
namespace {
uint32_t toEpoll(uint32_t e) {
  uint32_t r = 0;
  if (e & kFdRead) r |= EPOLLIN;
  if (e & kFdWrite) r |= EPOLLOUT;
  return r | EPOLLRDHUP;
}
uint32_t fromEpoll(uint32_t e) {
  uint32_t r = 0;
  if (e & EPOLLIN) r |= kFdRead;
  if (e & EPOLLOUT) r |= kFdWrite;
  if (e & (EPOLLHUP | EPOLLRDHUP)) r |= kFdHangup;
  if (e & EPOLLERR) r |= kFdError;
  return r;
}
}  // namespace

EpollLoop::EpollLoop() {
  epfd_ = epoll_create1(EPOLL_CLOEXEC);
  wakefd_ = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
  if (epfd_ < 0 || wakefd_ < 0) throw std::runtime_error("epoll/eventfd creation failed");
  epoll_event ev{};
  ev.events = EPOLLIN;
  ev.data.fd = wakefd_;
  epoll_ctl(epfd_, EPOLL_CTL_ADD, wakefd_, &ev);
}

EpollLoop::~EpollLoop() {
  if (wakefd_ >= 0) close(wakefd_);
  if (epfd_ >= 0) close(epfd_);
}

int64_t EpollLoop::nowMs() const {
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

void EpollLoop::post(std::function<void()> fn) {
  {
    std::lock_guard<std::mutex> g(postMu_);
    posted_.push_back(std::move(fn));
  }
  uint64_t one = 1;
  ssize_t r = write(wakefd_, &one, sizeof one);
  (void)r;
}

TimerId EpollLoop::setTimer(int64_t delayMs, std::function<void()> fn) {
  TimerId id = nextTimer_++;
  int64_t due = nowMs() + std::max<int64_t>(0, delayMs);
  timers_[id] = {due, std::move(fn)};
  timerOrder_.emplace(due, id);
  return id;
}

void EpollLoop::cancelTimer(TimerId id) {
  auto it = timers_.find(id);
  if (it == timers_.end()) return;
  auto range = timerOrder_.equal_range(it->second.first);
  for (auto o = range.first; o != range.second; ++o)
    if (o->second == id) { timerOrder_.erase(o); break; }
  timers_.erase(it);
}

bool EpollLoop::watchFd(int fd, uint32_t events, FdCallback cb) {
  epoll_event ev{};
  ev.events = toEpoll(events);
  ev.data.fd = fd;
  if (epoll_ctl(epfd_, EPOLL_CTL_ADD, fd, &ev) != 0) return false;
  fds_[fd] = std::move(cb);
  return true;
}

bool EpollLoop::modifyFd(int fd, uint32_t events) {
  epoll_event ev{};
  ev.events = toEpoll(events);
  ev.data.fd = fd;
  return epoll_ctl(epfd_, EPOLL_CTL_MOD, fd, &ev) == 0;
}

void EpollLoop::unwatchFd(int fd) {
  epoll_ctl(epfd_, EPOLL_CTL_DEL, fd, nullptr);
  fds_.erase(fd);
}

void EpollLoop::runDueTimers() {
  int64_t now = nowMs();
  while (!timerOrder_.empty() && timerOrder_.begin()->first <= now) {
    TimerId id = timerOrder_.begin()->second;
    timerOrder_.erase(timerOrder_.begin());
    auto it = timers_.find(id);
    if (it == timers_.end()) continue;
    auto fn = std::move(it->second.second);
    timers_.erase(it);
    fn();
  }
}

void EpollLoop::drainPosted() {
  std::vector<std::function<void()>> batch;
  {
    std::lock_guard<std::mutex> g(postMu_);
    batch.swap(posted_);
  }
  for (auto& fn : batch) fn();
}

void EpollLoop::iterate(int timeoutMs) {
  epoll_event events[64];
  int n = epoll_wait(epfd_, events, 64, timeoutMs);
  for (int i = 0; i < n; ++i) {
    int fd = events[i].data.fd;
    if (fd == wakefd_) {
      uint64_t v;
      ssize_t r = read(wakefd_, &v, sizeof v);
      (void)r;
      continue;
    }
    auto it = fds_.find(fd);
    if (it == fds_.end()) continue;
    auto cb = it->second;  // copy: the callback may unwatch itself
    cb(fromEpoll(events[i].events));
  }
  drainPosted();
  runDueTimers();
}

void EpollLoop::run() {
  stop_ = false;
  while (!stop_) {
    int timeout = 1000;
    if (!timerOrder_.empty()) {
      int64_t d = timerOrder_.begin()->first - nowMs();
      timeout = static_cast<int>(std::clamp<int64_t>(d, 0, 1000));
    }
    iterate(timeout);
  }
}

void EpollLoop::runFor(int64_t ms) {
  stop_ = false;
  int64_t end = nowMs() + ms;
  while (!stop_ && nowMs() < end) {
    int64_t timeout = end - nowMs();
    if (!timerOrder_.empty()) timeout = std::min<int64_t>(timeout, std::max<int64_t>(0, timerOrder_.begin()->first - nowMs()));
    iterate(static_cast<int>(std::clamp<int64_t>(timeout, 0, 100)));
  }
}

void EpollLoop::stop() {
  stop_ = true;
  uint64_t one = 1;
  ssize_t r = write(wakefd_, &one, sizeof one);
  (void)r;
}

}  // namespace kc
