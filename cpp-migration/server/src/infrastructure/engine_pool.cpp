#include "infrastructure/engine_pool.hpp"

#include <algorithm>

#include "util/log.hpp"

namespace kc {

EnginePool::EnginePool(IIoLoop& loop, EnginePoolOptions opts, Metrics* metrics)
    : loop_(loop), opts_(std::move(opts)), metrics_(metrics), cache_(static_cast<size_t>(std::max(0, opts_.cacheEntries)), opts_.cacheTtlMs) {}

EnginePool::~EnginePool() { shutdown(); }

void EnginePool::start() {
  for (int i = 0; i < opts_.poolSize; ++i) {
    Slot slot;
    UciSession::Callbacks cb;
    cb.onIdle = [this](UciSession&) { dispatch(); };
    cb.onDead = [this](UciSession& s) { onSessionDead(s); };
    slot.session = std::make_unique<UciSession>(i, loop_, opts_.session, cb, metrics_);
    sessions_.push_back(std::move(slot));
  }
  for (auto& s : sessions_) s.session->start();
}

void EnginePool::shutdown() {
  if (shuttingDown_) return;
  shuttingDown_ = true;
  for (auto& s : sessions_) {
    if (s.respawn) loop_.cancelTimer(s.respawn);
    s.respawn = 0;
    if (s.session) s.session->shutdown();
  }
  for (auto& [id, job] : jobs_)
    if (job->waitTimer) loop_.cancelTimer(job->waitTimer);
  for (auto& [id, job] : jobs_) {
    for (auto& w : job->waiters) failAsync(w.cb, makeError("ENGINE_UNAVAILABLE", "server is shutting down"));
  }
  jobs_.clear();
  waiterToJob_.clear();
  queues_[0].clear();
  queues_[1].clear();
  inflightByKey_.clear();
  ownerCounts_.clear();
}

size_t EnginePool::idleSessions() const {
  size_t n = 0;
  for (auto& s : sessions_) if (s.session->state() == UciSession::State::Idle) ++n;
  return n;
}

EngineCapabilities EnginePool::capabilities() const {
  for (auto& s : sessions_)
    if (s.session->everReady()) return s.session->capabilities();
  return EngineCapabilities{};
}

bool EnginePool::healthy() const {
  if (shuttingDown_) return false;
  for (auto& s : sessions_)
    if (s.session->everReady() && s.session->state() != UciSession::State::Dead) return true;
  return false;
}

std::string EnginePool::version() const {
  for (auto& s : sessions_)
    if (s.session->everReady()) return s.session->version();
  return "";
}

std::string EnginePool::cacheKey(const SearchRequest& r, const std::string& version) {
  // first four FEN fields: halfmove and fullmove counters do not change the evaluation
  size_t spaces = 0, i = 0;
  for (; i < r.fen.size(); ++i) {
    if (r.fen[i] == ' ' && ++spaces == 4) break;
  }
  std::string k = r.fen.substr(0, i);
  k += "|d" + std::to_string(r.limits.depth) + "|t" + std::to_string(r.limits.movetimeMs) + "|n" + std::to_string(r.limits.nodes);
  k += "|m" + std::to_string(r.multiPv) + "|e" + (r.elo ? std::to_string(*r.elo) : "-") + "|v" + version;
  return k;
}

void EnginePool::failAsync(SearchCallback cb, Error e) {
  loop_.post([cb = std::move(cb), e = std::move(e)] { cb(e); });
}

void EnginePool::updateGauges() {
  if (!metrics_) return;
  metrics_->set("kc_engine_queue_depth", static_cast<double>(queueDepth()));
  metrics_->set("kc_engine_idle_sessions", static_cast<double>(idleSessions()));
}

JobId EnginePool::submit(SearchRequest req, SearchCallback done) {
  JobId id = nextWaiter_++;
  auto reject = [&](const char* code, const std::string& msg, int retryMs = 0) {
    if (metrics_) metrics_->inc(std::string("kc_engine_rejected_total{reason=\"") + code + "\"}");
    failAsync(std::move(done), makeError(code, msg, retryMs));
    return id;
  };
  if (shuttingDown_) return reject("ENGINE_UNAVAILABLE", "server is shutting down");
  if (!req.limits.any()) return reject("INVALID_REQUEST", "search needs a depth, movetime or nodes limit");
  if (!healthy()) return reject("ENGINE_UNAVAILABLE", "no engine is available", 2000);

  EngineCapabilities caps = capabilities();
  if (req.elo) {
    if (!caps.eloSupported) return reject("ENGINE_ELO_UNSUPPORTED", "this engine cannot limit its strength");
    if (*req.elo < caps.eloMin || *req.elo > caps.eloMax)
      return reject("ENGINE_ELO_OUT_OF_RANGE", "elo must be between " + std::to_string(caps.eloMin) + " and " + std::to_string(caps.eloMax));
  }
  if (req.multiPv < 1 || req.multiPv > std::max(1, caps.maxMultiPv)) return reject("INVALID_REQUEST", "unsupported multipv");

  const bool analysis = req.purpose == SearchPurpose::Analysis;
  std::string key;
  if (analysis) {
    key = cacheKey(req, version());
    if (auto hit = cache_.get(key, loop_.nowMs())) {
      hit->fromCache = true;
      if (metrics_) metrics_->inc("kc_engine_cache_hits_total");
      loop_.post([cb = std::move(done), r = std::move(*hit)]() mutable { cb(std::move(r)); });
      return id;
    }
  }

  const std::string owner = req.ownerKey;
  if (!owner.empty() && ownerCounts_[owner] >= opts_.ownerMaxJobs) return reject("ENGINE_BUSY", "too many engine jobs for this client", 1000);

  if (analysis) {  // coalesce with an identical queued or running search
    auto it = inflightByKey_.find(key);
    if (it != inflightByKey_.end()) {
      Job& j = *jobs_.at(it->second);
      j.waiters.push_back({id, std::move(done), owner});
      waiterToJob_[id] = j.dbId;
      if (!owner.empty()) ++ownerCounts_[owner];
      if (metrics_) metrics_->inc("kc_engine_coalesced_total");
      return id;
    }
  }

  if (static_cast<int>(queueDepth()) >= opts_.queueMax) {
    int retry = 500 + static_cast<int>(queueDepth()) * 50;
    return reject("ENGINE_BUSY", "the engine queue is full", retry);
  }

  auto job = std::make_unique<Job>();
  job->dbId = nextJob_++;
  job->req = std::move(req);
  job->key = key;
  job->waiters.push_back({id, std::move(done), owner});
  if (!owner.empty()) ++ownerCounts_[owner];
  uint64_t dbId = job->dbId;
  waiterToJob_[id] = dbId;
  if (analysis) inflightByKey_[key] = dbId;
  queues_[analysis ? 1 : 0].push_back(dbId);
  int waitMs = analysis ? opts_.analysisWaitMs : opts_.moveWaitMs;
  job->waitTimer = loop_.setTimer(waitMs, [this, dbId] { expireWaiting(dbId); });
  jobs_[dbId] = std::move(job);
  updateGauges();
  loop_.post([this] { dispatch(); });
  return id;
}

void EnginePool::expireWaiting(uint64_t dbId) {
  auto it = jobs_.find(dbId);
  if (it == jobs_.end() || it->second->running) return;
  it->second->waitTimer = 0;
  int retry = 500 + static_cast<int>(queueDepth()) * 50;
  auto waiters = std::move(it->second->waiters);
  it->second->waiters.clear();
  for (auto& w : waiters) {
    releaseOwner(w.owner);
    waiterToJob_.erase(w.id);
    if (metrics_) metrics_->inc("kc_engine_rejected_total{reason=\"wait_timeout\"}");
    failAsync(std::move(w.cb), makeError("ENGINE_BUSY", "timed out waiting for an engine", retry));
  }
  eraseJob(dbId);
}

void EnginePool::releaseOwner(const std::string& owner) {
  if (owner.empty()) return;
  auto it = ownerCounts_.find(owner);
  if (it == ownerCounts_.end()) return;
  if (--it->second <= 0) ownerCounts_.erase(it);
}

void EnginePool::eraseJob(uint64_t dbId) {
  auto it = jobs_.find(dbId);
  if (it == jobs_.end()) return;
  Job& j = *it->second;
  if (j.waitTimer) loop_.cancelTimer(j.waitTimer);
  if (!j.key.empty()) {
    auto f = inflightByKey_.find(j.key);
    if (f != inflightByKey_.end() && f->second == dbId) inflightByKey_.erase(f);
  }
  for (auto& q : queues_) q.erase(std::remove(q.begin(), q.end(), dbId), q.end());
  jobs_.erase(it);
  updateGauges();
}

void EnginePool::cancel(JobId id) {
  auto wi = waiterToJob_.find(id);
  if (wi == waiterToJob_.end()) return;
  uint64_t dbId = wi->second;
  waiterToJob_.erase(wi);
  auto ji = jobs_.find(dbId);
  if (ji == jobs_.end()) return;
  Job& j = *ji->second;
  auto w = std::find_if(j.waiters.begin(), j.waiters.end(), [&](const Waiter& x) { return x.id == id; });
  if (w != j.waiters.end()) {
    releaseOwner(w->owner);
    j.waiters.erase(w);
  }
  if (!j.waiters.empty()) return;
  if (j.running && j.session) j.session->cancel();  // stop the search; its result is discarded (ENG-05)
  if (metrics_) metrics_->inc("kc_engine_cancelled_total");
  eraseJob(dbId);
}

void EnginePool::dispatch() {
  if (shuttingDown_) return;
  for (auto& slot : sessions_) {
    UciSession& s = *slot.session;
    if (s.state() != UciSession::State::Idle) continue;
    uint64_t dbId = 0;
    for (auto& q : queues_) {  // Move jobs (queue 0) have priority over Analysis (queue 1)
      if (!q.empty()) { dbId = q.front(); q.pop_front(); break; }
    }
    if (!dbId) break;
    auto it = jobs_.find(dbId);
    if (it == jobs_.end()) continue;
    Job& j = *it->second;
    if (j.waitTimer) { loop_.cancelTimer(j.waitTimer); j.waitTimer = 0; }
    j.running = true;
    j.session = &s;
    slot.failures = 0;
    s.begin(j.req, [this, dbId](Result<SearchResult> r) { onJobDone(dbId, std::move(r)); });
  }
  updateGauges();
}

void EnginePool::onJobDone(uint64_t dbId, Result<SearchResult> res) {
  auto it = jobs_.find(dbId);
  if (it == jobs_.end()) return;  // cancelled meanwhile
  auto waiters = std::move(it->second->waiters);
  std::string key = it->second->key;
  const bool analysis = it->second->req.purpose == SearchPurpose::Analysis;
  it->second->waiters.clear();
  if (res.ok() && analysis && !res.value().truncated && !key.empty()) cache_.put(key, res.value(), loop_.nowMs());
  for (auto& w : waiters) {
    waiterToJob_.erase(w.id);
    releaseOwner(w.owner);
  }
  eraseJob(dbId);
  for (auto& w : waiters) w.cb(res);
}

void EnginePool::onSessionDead(UciSession& s) {
  if (shuttingDown_) return;
  for (auto& slot : sessions_) {
    if (slot.session.get() != &s) continue;
    ++slot.failures;
    int backoff = std::min(30000, 250 << std::min(slot.failures, 7));
    Log::info("engine respawn scheduled", {{"session", s.id()}, {"delayMs", backoff}});
    UciSession* sp = &s;
    slot.respawn = loop_.setTimer(backoff, [this, sp] {
      for (auto& sl : sessions_) if (sl.session.get() == sp) sl.respawn = 0;
      if (!shuttingDown_) sp->start();
    });
    return;
  }
}

}  // namespace kc
