#include "infrastructure/uci_session.hpp"

#include <algorithm>

#include "util/log.hpp"

namespace kc {

UciSession::UciSession(int id, IIoLoop& loop, UciSessionConfig cfg, Callbacks cb, Metrics* metrics)
    : id_(id), loop_(loop), cfg_(std::move(cfg)), cb_(std::move(cb)), metrics_(metrics) {}

UciSession::~UciSession() {
  clearTimer();
  if (softTimer_) loop_.cancelTimer(softTimer_);
  if (proc_) {
    loop_.unwatchFd(proc_->stdoutFd());
    proc_.reset();
  }
}

void UciSession::armTimer(int ms, std::function<void()> fn) {
  clearTimer();
  timer_ = loop_.setTimer(ms, [this, fn = std::move(fn)] {
    timer_ = 0;
    fn();
  });
}

void UciSession::clearTimer() {
  if (timer_) { loop_.cancelTimer(timer_); timer_ = 0; }
}

void UciSession::start() {
  auto spawned = ChildProcess::spawn(cfg_.path, cfg_.args);
  if (!spawned) {
    Log::warn("engine spawn failed", {{"session", id_}, {"error", spawned.error().message}});
    state_ = State::Dead;
    loop_.post([this] { if (cb_.onDead) cb_.onDead(*this); });
    return;
  }
  proc_ = std::make_unique<ChildProcess>(std::move(spawned.value()));
  rx_.clear();
  tx_.clear();
  writeWatched_ = false;
  uciokSeen_ = false;
  applied_.clear();
  currentGameKey_.clear();
  state_ = State::Starting;
  loop_.watchFd(proc_->stdoutFd(), kFdRead, [this](uint32_t ev) { onFdEvent(ev); });
  armTimer(cfg_.startupTimeoutMs, [this] { Log::warn("engine startup timeout", {{"session", id_}}); fail(makeError("ENGINE_UNAVAILABLE", "engine did not start in time")); });
  sendLine("uci");
}

void UciSession::sendLine(const std::string& line) {
  if (!proc_) return;
  tx_ += line;
  tx_.push_back('\n');
  flushWrites();
}

void UciSession::flushWrites() {
  if (!proc_) return;
  while (!tx_.empty()) {
    long w = proc_->writeSome(tx_.data(), tx_.size());
    if (w == -1) {
      if (!writeWatched_ && proc_->stdinFd() >= 0) {
        writeWatched_ = loop_.watchFd(proc_->stdinFd(), kFdWrite, [this](uint32_t ev) {
          if (ev & (kFdError | kFdHangup)) { fail(makeError("ENGINE_UNAVAILABLE", "engine stdin closed")); return; }
          flushWrites();
        });
      }
      return;
    }
    if (w < 0) {  // EPIPE and friends: the process is gone (ENG-01)
      fail(makeError("ENGINE_UNAVAILABLE", "engine stdin closed"));
      return;
    }
    tx_.erase(0, static_cast<size_t>(w));
  }
  if (writeWatched_ && proc_) {
    loop_.unwatchFd(proc_->stdinFd());
    writeWatched_ = false;
  }
}

void UciSession::onFdEvent(uint32_t events) {
  if (!proc_) return;
  bool eof = false;
  while (true) {
    long n = proc_->readSome(rx_);
    if (n > 0) continue;
    if (n == 0) { eof = true; break; }
    if (n == -2) { eof = true; break; }
    break;  // would block
  }
  size_t pos;
  while ((pos = rx_.find('\n')) != std::string::npos) {
    std::string line = rx_.substr(0, pos);
    rx_.erase(0, pos + 1);
    if (!line.empty() && line.back() == '\r') line.pop_back();
    onLine(line);
    if (!proc_) return;  // a line handler may have killed us
  }
  if (rx_.size() > 65536) { fail(makeError("ENGINE_UNAVAILABLE", "engine output line too long")); return; }
  if (eof || (events & kFdError)) fail(makeError("ENGINE_UNAVAILABLE", "engine process exited"));
}

void UciSession::applyOption(const std::string& name, const std::string& value) {
  auto it = applied_.find(name);
  if (it != applied_.end() && it->second == value) return;  // only changes are sent (ENG-10)
  applied_[name] = value;
  sendLine("setoption name " + name + " value " + value);
}

void UciSession::onLine(const std::string& line) {
  switch (state_) {
    case State::Starting: {
      if (line.rfind("id name ", 0) == 0) { version_ = line.substr(8); return; }
      if (auto opt = parseUciOption(line)) {
        if (opt->name == "Hash") hasHash_ = true;
        else if (opt->name == "Threads") hasThreads_ = true;
        else if (opt->name == "MultiPV") { hasMultiPv_ = true; if (opt->max) caps_.maxMultiPv = static_cast<int>(std::min<int64_t>(*opt->max, 500)); }
        else if (opt->name == "UCI_LimitStrength") hasLimit_ = true;
        else if (opt->name == "UCI_Elo" && opt->min && opt->max) { hasElo_ = true; caps_.eloMin = static_cast<int>(*opt->min); caps_.eloMax = static_cast<int>(*opt->max); }
        return;
      }
      if (line == "uciok") {
        uciokSeen_ = true;
        caps_.eloSupported = hasElo_ && hasLimit_;
        caps_.known = true;
        if (hasHash_) applyOption("Hash", std::to_string(cfg_.hashMb));
        if (hasThreads_) applyOption("Threads", std::to_string(cfg_.threads));
        sendLine("isready");
        return;
      }
      if (line == "readyok" && uciokSeen_) {
        everReady_ = true;
        becomeIdle();
      }
      return;
    }
    case State::Preparing: {
      // everything before readyok is stale output from an earlier search and is dropped
      if (line == "readyok") {
        clearTimer();
        if (cancelRequested_) { cancelRequested_ = false; done_ = nullptr; becomeIdle(); return; }
        beginSearchCommands();
      }
      return;
    }
    case State::Searching:
    case State::Stopping: {
      if (auto info = parseUciInfo(line)) { noteInfo(*info); return; }
      if (auto best = parseBestmove(line)) {
        bestMove_ = best->empty() ? std::nullopt : std::optional<std::string>(*best);
        if (state_ == State::Searching) { finishSearch(false); return; }
        // Stopping: the engine is free again
        clearTimer();
        StopReason why = stopReason_;
        stopReason_ = StopReason::None;
        if (why == StopReason::SoftDeadline) finishSearch(true);
        else { done_ = nullptr; becomeIdle(); }
      }
      return;
    }
    default: return;  // Idle / Dead: stray output is ignored
  }
}

void UciSession::noteInfo(const UciInfo& info) {
  if (info.pv.empty() || !info.score || info.scoreIsBound || !info.depth) return;  // exact, complete lines only (ENG-08)
  EngineLine& l = slots_[info.multipv];
  if (l.depth > *info.depth) return;
  l.rank = info.multipv;
  l.depth = *info.depth;
  l.score = info.score;
  l.nodes = info.nodes;
  l.timeMs = info.timeMs;
  l.pv = info.pv;
}

void UciSession::becomeIdle() {
  clearTimer();
  state_ = State::Idle;
  req_ = SearchRequest{};
  done_ = nullptr;
  loop_.post([this] {
    if (state_ == State::Idle && cb_.onIdle) cb_.onIdle(*this);
  });
}

void UciSession::begin(SearchRequest req, Done done) {
  if (state_ != State::Idle) {
    loop_.post([done = std::move(done)] { done(makeError("ENGINE_UNAVAILABLE", "engine session not ready")); });
    return;
  }
  req_ = std::move(req);
  done_ = std::move(done);
  slots_.clear();
  bestMove_.reset();
  cancelRequested_ = false;
  stopReason_ = StopReason::None;
  jobStartMs_ = loop_.nowMs();
  state_ = State::Preparing;

  if (hasMultiPv_) applyOption("MultiPV", std::to_string(std::clamp(req_.multiPv, 1, std::max(1, caps_.maxMultiPv))));
  if (hasLimit_ && hasElo_) {
    if (req_.elo) {
      applyOption("UCI_LimitStrength", "true");
      applyOption("UCI_Elo", std::to_string(std::clamp(*req_.elo, caps_.eloMin, caps_.eloMax)));
    } else {
      applyOption("UCI_LimitStrength", "false");
    }
  }
  if (!req_.gameKey.empty() && req_.gameKey != currentGameKey_) {
    currentGameKey_ = req_.gameKey;
    sendLine("ucinewgame");
  }
  sendLine("isready");
  armTimer(cfg_.prepareTimeoutMs, [this] { fail(makeError("ENGINE_UNAVAILABLE", "engine did not answer isready")); });
}

void UciSession::beginSearchCommands() {
  state_ = State::Searching;
  std::string go = "go";
  if (req_.limits.depth > 0) go += " depth " + std::to_string(req_.limits.depth);
  if (req_.limits.movetimeMs > 0) go += " movetime " + std::to_string(req_.limits.movetimeMs);
  if (req_.limits.nodes > 0) go += " nodes " + std::to_string(req_.limits.nodes);
  sendLine("position fen " + req_.fen);
  sendLine(go);
  if (req_.softDeadlineMs > 0) {
    softTimer_ = loop_.setTimer(req_.softDeadlineMs, [this] {
      softTimer_ = 0;
      if (state_ == State::Searching) sendStop(StopReason::SoftDeadline);
    });
  }
}

void UciSession::sendStop(StopReason why) {
  state_ = State::Stopping;
  stopReason_ = why;
  if (softTimer_) { loop_.cancelTimer(softTimer_); softTimer_ = 0; }
  sendLine("stop");
  armTimer(cfg_.stopGraceMs, [this] {
    Log::warn("engine ignored stop; killing", {{"session", id_}});
    if (metrics_) metrics_->inc("kc_engine_stop_timeouts_total");
    fail(makeError("SEARCH_TIMEOUT", "engine did not stop in time"));
  });
}

void UciSession::finishSearch(bool truncated) {
  if (softTimer_) { loop_.cancelTimer(softTimer_); softTimer_ = 0; }
  clearTimer();
  SearchResult r;
  r.bestMove = bestMove_;
  for (auto& [rank, line] : slots_) r.lines.push_back(line);
  if (!r.lines.empty()) {
    r.completedDepth = r.lines.front().depth;
    r.nodes = r.lines.front().nodes;
  }
  r.timeMs = loop_.nowMs() - jobStartMs_;
  r.truncated = truncated;
  r.engineVersion = version_;
  if (metrics_) {
    metrics_->inc("kc_engine_searches_total");
    if (truncated) metrics_->inc("kc_engine_truncated_total");
    metrics_->observe("kc_engine_search_ms", static_cast<double>(r.timeMs));
  }
  Done done = std::move(done_);
  done_ = nullptr;
  becomeIdle();  // the session is free before the owner hears about the result
  if (done) done(std::move(r));
}

void UciSession::cancel() {
  switch (state_) {
    case State::Preparing: cancelRequested_ = true; done_ = nullptr; break;
    case State::Searching: done_ = nullptr; sendStop(StopReason::Cancelled); break;
    case State::Stopping: done_ = nullptr; stopReason_ = StopReason::Cancelled; break;
    default: break;
  }
}

void UciSession::fail(const Error& jobError) {
  if (state_ == State::Dead && !proc_) return;
  clearTimer();
  if (softTimer_) { loop_.cancelTimer(softTimer_); softTimer_ = 0; }
  if (proc_) {
    loop_.unwatchFd(proc_->stdoutFd());
    if (writeWatched_) loop_.unwatchFd(proc_->stdinFd());
    writeWatched_ = false;
    proc_->killAndReap();
    proc_.reset();
  }
  State was = state_;
  state_ = State::Dead;
  Done done = std::move(done_);
  done_ = nullptr;
  if (metrics_) metrics_->inc("kc_engine_restarts_total");
  Log::warn("engine session died", {{"session", id_}, {"reason", jobError.message}});
  if (done && (was == State::Preparing || was == State::Searching || was == State::Stopping)) done(jobError);
  loop_.post([this] { if (cb_.onDead) cb_.onDead(*this); });
}

void UciSession::shutdown() {
  clearTimer();
  if (softTimer_) { loop_.cancelTimer(softTimer_); softTimer_ = 0; }
  done_ = nullptr;
  cb_ = Callbacks{};
  if (proc_) {
    loop_.unwatchFd(proc_->stdoutFd());
    if (writeWatched_) loop_.unwatchFd(proc_->stdinFd());
    writeWatched_ = false;
    proc_->killAndReap();
    proc_.reset();
  }
  state_ = State::Dead;
}

}  // namespace kc
