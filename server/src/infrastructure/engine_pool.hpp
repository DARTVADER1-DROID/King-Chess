#pragma once
// IEngineGateway implementation: a pool of UciSessions behind a bounded priority queue with
// admission control, wait timeouts, cancellation, result cache and identical-request coalescing.
#include <deque>
#include <map>
#include <memory>
#include <unordered_map>
#include <vector>

#include "application/engine_port.hpp"
#include "application/ports.hpp"
#include "infrastructure/uci_session.hpp"
#include "util/clock.hpp"
#include "util/lru_cache.hpp"
#include "util/metrics.hpp"

namespace kc {

struct EnginePoolOptions {
  UciSessionConfig session;
  int poolSize = 2;
  int queueMax = 64;
  int moveWaitMs = 5000;
  int analysisWaitMs = 2000;
  int ownerMaxJobs = 2;
  int cacheEntries = 2048;
  int cacheTtlMs = 600000;
};

class EnginePool final : public IEngineGateway {
 public:
  EnginePool(IIoLoop& loop, EnginePoolOptions opts, Metrics* metrics = nullptr);
  ~EnginePool() override;

  void start();
  void shutdown();

  JobId submit(SearchRequest request, SearchCallback done) override;
  void cancel(JobId id) override;
  EngineCapabilities capabilities() const override;
  bool healthy() const override;
  std::string version() const override;

  size_t queueDepth() const { return queues_[0].size() + queues_[1].size(); }
  size_t sessionCount() const { return sessions_.size(); }
  size_t idleSessions() const;

 private:
  struct Waiter { JobId id; SearchCallback cb; std::string owner; };
  struct Job {
    uint64_t dbId = 0;
    SearchRequest req;
    std::vector<Waiter> waiters;
    std::string key;           // analysis coalescing/cache key, empty for Move jobs
    bool running = false;
    UciSession* session = nullptr;
    TimerId waitTimer = 0;
  };
  struct Slot {
    std::unique_ptr<UciSession> session;
    int failures = 0;
    TimerId respawn = 0;
  };

  void dispatch();
  void onJobDone(uint64_t dbId, Result<SearchResult> res);
  void onSessionDead(UciSession& s);
  void failAsync(SearchCallback cb, Error e);
  void releaseOwner(const std::string& owner);
  void eraseJob(uint64_t dbId);
  void expireWaiting(uint64_t dbId);
  void updateGauges();
  static std::string cacheKey(const SearchRequest& r, const std::string& version);

  IIoLoop& loop_;
  EnginePoolOptions opts_;
  Metrics* metrics_;
  std::vector<Slot> sessions_;
  std::unordered_map<uint64_t, std::unique_ptr<Job>> jobs_;
  std::unordered_map<JobId, uint64_t> waiterToJob_;
  std::deque<uint64_t> queues_[2];
  std::unordered_map<std::string, uint64_t> inflightByKey_;
  std::unordered_map<std::string, int> ownerCounts_;
  LruCache<std::string, SearchResult> cache_;
  uint64_t nextJob_ = 1;
  JobId nextWaiter_ = 1;
  bool shuttingDown_ = false;
};

}  // namespace kc
