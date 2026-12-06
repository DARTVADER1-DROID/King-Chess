#pragma once
// One Stockfish-compatible process driven by an explicit state machine.
//
// Invariants (these close ENG-01, ENG-02, ENG-04, ENG-05):
//  * every stream error, EOF or timeout moves the session to Dead; a Dead process is never reused
//  * every search is preceded by `isready`; anything the engine printed before that readyok
//    (stale bestmove lines included) is discarded, so a result can never belong to another search
//  * exactly one bestmove is consumed per `go`; if it does not arrive after `stop` within the
//    grace period the process is killed
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <string>

#include "application/engine_port.hpp"
#include "application/ports.hpp"
#include "infrastructure/child_process.hpp"
#include "infrastructure/uci_parser.hpp"
#include "util/metrics.hpp"

namespace kc {

struct UciSessionConfig {
  std::string path = "stockfish";
  std::vector<std::string> args;
  int hashMb = 16;
  int threads = 1;
  int startupTimeoutMs = 5000;
  int prepareTimeoutMs = 3000;
  int stopGraceMs = 2000;
};

class UciSession {
 public:
  enum class State { Starting, Idle, Preparing, Searching, Stopping, Dead };
  struct Callbacks {
    std::function<void(UciSession&)> onIdle;  // became ready for a job
    std::function<void(UciSession&)> onDead;  // process gone; owner decides about respawn
  };
  using Done = std::function<void(Result<SearchResult>)>;

  UciSession(int id, IIoLoop& loop, UciSessionConfig cfg, Callbacks cb, Metrics* metrics = nullptr);
  ~UciSession();
  UciSession(const UciSession&) = delete;
  UciSession& operator=(const UciSession&) = delete;

  void start();
  void begin(SearchRequest req, Done done);  // precondition: state() == Idle
  void cancel();                              // discard the running job; the callback is never invoked
  void shutdown();                            // ask the engine to quit, then kill

  int id() const { return id_; }
  State state() const { return state_; }
  const EngineCapabilities& capabilities() const { return caps_; }
  const std::string& version() const { return version_; }
  bool everReady() const { return everReady_; }

 private:
  enum class StopReason { None, SoftDeadline, Cancelled };

  void onFdEvent(uint32_t events);
  void onLine(const std::string& line);
  void sendLine(const std::string& line);
  void flushWrites();
  void fail(const Error& jobError);
  void becomeIdle();
  void armTimer(int ms, std::function<void()> fn);
  void clearTimer();
  void beginSearchCommands();
  void finishSearch(bool truncated);
  void sendStop(StopReason why);
  void applyOption(const std::string& name, const std::string& value);
  void noteInfo(const UciInfo& info);

  int id_;
  IIoLoop& loop_;
  UciSessionConfig cfg_;
  Callbacks cb_;
  Metrics* metrics_;

  std::unique_ptr<ChildProcess> proc_;
  State state_ = State::Dead;
  std::string rx_;
  std::string tx_;
  bool writeWatched_ = false;
  TimerId timer_ = 0;       // startup / prepare / stop-grace timer
  TimerId softTimer_ = 0;   // soft search deadline
  bool uciokSeen_ = false;
  bool everReady_ = false;
  bool cancelRequested_ = false;
  StopReason stopReason_ = StopReason::None;

  EngineCapabilities caps_;
  std::string version_;
  bool hasHash_ = false, hasThreads_ = false, hasMultiPv_ = false, hasLimit_ = false, hasElo_ = false;
  std::map<std::string, std::string> applied_;  // option name -> last value sent
  std::string currentGameKey_;

  // current job
  SearchRequest req_;
  Done done_;
  int64_t jobStartMs_ = 0;
  std::map<int, EngineLine> slots_;
  std::optional<std::string> bestMove_;
};

}  // namespace kc
