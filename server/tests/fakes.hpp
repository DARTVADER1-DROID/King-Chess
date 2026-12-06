#pragma once
// Test doubles for the application ports.
#include <algorithm>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "application/engine_port.hpp"
#include "application/ports.hpp"
#include "util/clock.hpp"
#include "util/json.hpp"

namespace kct {
using namespace kc;

class FakeTime final : public IClock, public ITimerService {
 public:
  int64_t nowMs() const override { return now_; }
  int64_t unixMs() const override { return 1700000000000 + now_; }
  TimerId setTimer(int64_t delayMs, std::function<void()> fn) override {
    TimerId id = next_++;
    timers_[id] = {now_ + delayMs, std::move(fn)};
    return id;
  }
  void cancelTimer(TimerId id) override { timers_.erase(id); }
  void advance(int64_t ms) {
    int64_t target = now_ + ms;
    while (true) {
      TimerId best = 0;
      int64_t bestDue = INT64_MAX;
      for (auto& [id, t] : timers_)
        if (t.first <= target && (t.first < bestDue || (t.first == bestDue && id < best))) { best = id; bestDue = t.first; }
      if (!best) break;
      now_ = std::max(now_, bestDue);
      auto fn = std::move(timers_[best].second);
      timers_.erase(best);
      fn();
    }
    now_ = target;
  }
  size_t pendingTimers() const { return timers_.size(); }

 private:
  int64_t now_ = 1000;
  TimerId next_ = 1;
  std::map<TimerId, std::pair<int64_t, std::function<void()>>> timers_;
};

class FakePublisher final : public IEventPublisher {
 public:
  struct Msg { ConnectionId to; Json json; };
  std::vector<Msg> sent;
  std::vector<std::pair<ConnectionId, int>> closed;

  void send(ConnectionId to, const Json& m) override { sent.push_back({to, m}); }
  void close(ConnectionId c, int code, const std::string&) override { closed.push_back({c, code}); }

  static std::string typeOf(const Json& j) { auto* t = j.find("type"); return t && t->isString() ? t->str() : ""; }
  int count(ConnectionId c, const std::string& type) const {
    int n = 0;
    for (auto& m : sent) if (m.to == c && typeOf(m.json) == type) ++n;
    return n;
  }
  const Json* last(ConnectionId c, const std::string& type) const {
    for (auto it = sent.rbegin(); it != sent.rend(); ++it) if (it->to == c && typeOf(it->json) == type) return &it->json;
    return nullptr;
  }
  const Json* payload(ConnectionId c, const std::string& type) const {
    auto* m = last(c, type);
    return m ? m->find("payload") : nullptr;
  }
  std::string lastErrorCode(ConnectionId c) const {
    auto* p = payload(c, "error");
    return p && p->find("code") ? p->find("code")->str() : "";
  }
  void clear() { sent.clear(); closed.clear(); }
};

class SeqRandom final : public IRandom {
 public:
  bool flip = true;
  std::string newId() override { return "id" + std::to_string(++id_); }
  std::string newToken() override { return "tok" + std::to_string(++tok_); }
  bool coinFlip() override { return flip; }

 private:
  int id_ = 0, tok_ = 0;
};

class FakeEngine final : public IEngineGateway {
 public:
  struct Job { SearchRequest req; SearchCallback cb; bool cancelled = false; bool done = false; };
  std::map<JobId, Job> jobs;
  bool isHealthy = true;
  EngineCapabilities caps{true, true, 1320, 3190, 3};
  JobId next = 1;

  JobId submit(SearchRequest r, SearchCallback cb) override {
    JobId id = next++;
    jobs[id] = Job{std::move(r), std::move(cb)};
    return id;
  }
  void cancel(JobId id) override { if (jobs.count(id)) jobs[id].cancelled = true; }
  EngineCapabilities capabilities() const override { return caps; }
  bool healthy() const override { return isHealthy; }
  std::string version() const override { return "fake"; }

  // Completes the oldest pending (not cancelled, not done) job.
  bool completeNext(const std::string& bestMove) {
    for (auto& [id, j] : jobs) {
      if (j.cancelled || j.done) continue;
      j.done = true;
      SearchResult r;
      if (!bestMove.empty()) r.bestMove = bestMove;
      j.cb(std::move(r));
      return true;
    }
    return false;
  }
  bool failNext(Error e) {
    for (auto& [id, j] : jobs) {
      if (j.cancelled || j.done) continue;
      j.done = true;
      j.cb(std::move(e));
      return true;
    }
    return false;
  }
  int pending() const { int n = 0; for (auto& [id, j] : jobs) if (!j.cancelled && !j.done) ++n; return n; }
  int cancelledCount() const { int n = 0; for (auto& [id, j] : jobs) if (j.cancelled) ++n; return n; }
  const Job* lastJob() const { return jobs.empty() ? nullptr : &jobs.rbegin()->second; }
};

}  // namespace kct

namespace kct {
// Runs posted work immediately and never touches file descriptors (account service tests).
class ImmediateLoop final : public IIoLoop {
 public:
  void post(std::function<void()> fn) override { fn(); }
  TimerId setTimer(int64_t, std::function<void()>) override { return 1; }
  void cancelTimer(TimerId) override {}
  bool watchFd(int, uint32_t, FdCallback) override { return false; }
  bool modifyFd(int, uint32_t) override { return false; }
  void unwatchFd(int) override {}
  int64_t nowMs() const override { return 0; }
};
}  // namespace kct
