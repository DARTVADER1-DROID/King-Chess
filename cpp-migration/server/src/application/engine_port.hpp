#pragma once
// Engine gateway port: what the application needs from a chess engine, nothing about UCI.
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "util/result.hpp"

namespace kc {

using JobId = uint64_t;  // 0 = invalid

enum class SearchPurpose { Move = 0, Analysis = 1 };

struct SearchLimits {
  int depth = 0;
  int movetimeMs = 0;
  int64_t nodes = 0;
  bool any() const { return depth > 0 || movetimeMs > 0 || nodes > 0; }
};

struct EngineScore {
  enum class Kind { Centipawns, Mate } kind = Kind::Centipawns;
  int value = 0;  // from the side to move's perspective
};

struct EngineLine {
  int rank = 1;
  int depth = 0;
  std::optional<EngineScore> score;
  int64_t nodes = 0;
  int64_t timeMs = 0;
  std::vector<std::string> pv;  // UCI moves
};

struct SearchRequest {
  std::string fen;
  SearchPurpose purpose = SearchPurpose::Move;
  SearchLimits limits;
  int multiPv = 1;
  std::optional<int> elo;
  int softDeadlineMs = 0;      // at this point the search is stopped and best-so-far returned
  std::string ownerKey;        // fairness and per-owner limits
  std::string gameKey;         // ucinewgame is sent when this changes between searches
};

struct SearchResult {
  std::optional<std::string> bestMove;  // UCI; empty when there is no legal move
  std::vector<EngineLine> lines;        // sorted by rank
  int completedDepth = 0;
  int64_t nodes = 0;
  int64_t timeMs = 0;
  bool truncated = false;               // stopped at the soft deadline
  bool fromCache = false;
  std::string engineVersion;
};

struct EngineCapabilities {
  bool known = false;
  bool eloSupported = false;
  int eloMin = 0;
  int eloMax = 0;
  int maxMultiPv = 1;
};

// Error codes: ENGINE_BUSY (retryAfterMs set), ENGINE_UNAVAILABLE, ENGINE_ELO_UNSUPPORTED,
// ENGINE_ELO_OUT_OF_RANGE, SEARCH_TIMEOUT, INVALID_REQUEST.
using SearchCallback = std::function<void(Result<SearchResult>)>;

class IEngineGateway {
 public:
  virtual ~IEngineGateway() = default;
  // The callback is invoked exactly once, never synchronously from submit(), unless cancel() is
  // called first, in which case it is never invoked.
  virtual JobId submit(SearchRequest request, SearchCallback done) = 0;
  virtual void cancel(JobId id) = 0;
  virtual EngineCapabilities capabilities() const = 0;
  virtual bool healthy() const = 0;
  virtual std::string version() const = 0;
};

}  // namespace kc
