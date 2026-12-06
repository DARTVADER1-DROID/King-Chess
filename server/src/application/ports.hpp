#pragma once
// Ports owned by the application layer. Infrastructure and transport implement them.
#include <cstdint>
#include <functional>
#include <string>

#include "util/json.hpp"

namespace kc {

using ConnectionId = uint64_t;
using TimerId = uint64_t;

// Outbound events to connected clients.
class IEventPublisher {
 public:
  virtual ~IEventPublisher() = default;
  virtual void send(ConnectionId to, const Json& message) = 0;
  virtual void close(ConnectionId conn, int code, const std::string& reason) = 0;
};

class ITimerService {
 public:
  virtual ~ITimerService() = default;
  virtual TimerId setTimer(int64_t delayMs, std::function<void()> fn) = 0;
  virtual void cancelTimer(TimerId id) = 0;
};

constexpr uint32_t kFdRead = 1;
constexpr uint32_t kFdWrite = 2;
constexpr uint32_t kFdHangup = 4;
constexpr uint32_t kFdError = 8;

// Single-threaded reactor abstraction: fd readiness, timers, deferred work.
class IIoLoop : public ITimerService {
 public:
  using FdCallback = std::function<void(uint32_t events)>;
  virtual void post(std::function<void()> fn) = 0;  // thread-safe, runs on the loop thread
  virtual bool watchFd(int fd, uint32_t events, FdCallback cb) = 0;
  virtual bool modifyFd(int fd, uint32_t events) = 0;
  virtual void unwatchFd(int fd) = 0;
  virtual int64_t nowMs() const = 0;
};

// Lets the analysis path ask whether a connection may use the engine (anti-cheat lock).
class IEngineAccessPolicy {
 public:
  virtual ~IEngineAccessPolicy() = default;
  virtual bool engineAccessAllowed(ConnectionId conn) const = 0;
};

}  // namespace kc
