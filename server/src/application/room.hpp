#pragma once
// Room aggregate state plus the small collaborators it owns (draw negotiation, seats).
#include <array>
#include <optional>
#include <string>

#include "application/commands.hpp"
#include "application/engine_port.hpp"
#include "application/ports.hpp"
#include "domain/game.hpp"
#include "domain/game_clock.hpp"

namespace kc {

enum class RoomState { Waiting, Active, Finished, Aborted };
enum class FinishReason { Checkmate, Stalemate, Insufficient, Fivefold, SeventyFive, Agreement, Resignation, Timeout, Abandonment, Claim };
enum class GameResult { WhiteWins, BlackWins, Draw };

inline const char* resultString(GameResult r) {
  switch (r) {
    case GameResult::WhiteWins: return "1-0";
    case GameResult::BlackWins: return "0-1";
    case GameResult::Draw: return "1/2-1/2";
  }
  return "1/2-1/2";
}
inline const char* reasonName(FinishReason r) {
  switch (r) {
    case FinishReason::Checkmate: return "checkmate";
    case FinishReason::Stalemate: return "stalemate";
    case FinishReason::Insufficient: return "insufficient";
    case FinishReason::Fivefold: return "fivefold";
    case FinishReason::SeventyFive: return "seventyfive";
    case FinishReason::Agreement: return "agreement";
    case FinishReason::Resignation: return "resignation";
    case FinishReason::Timeout: return "timeout";
    case FinishReason::Abandonment: return "abandonment";
    case FinishReason::Claim: return "claim";
  }
  return "";
}
inline const char* stateName(RoomState s) {
  switch (s) {
    case RoomState::Waiting: return "waiting";
    case RoomState::Active: return "active";
    case RoomState::Finished: return "finished";
    case RoomState::Aborted: return "aborted";
  }
  return "";
}

struct Seat {
  std::string playerId;
  std::string name;
  std::string tokenHash;  // hex(sha256(seatToken)); the token itself is never stored
  Color color = Color::White;
  ConnectionId conn = 0;
  bool connected = false;
  bool detached = false;  // left on purpose
  bool isEngine = false;
  TimerId graceTimer = 0;
};

// One outstanding offer, cooldown after a decline, bounded offers per game (GAME-04).
class DrawNegotiation {
 public:
  DrawNegotiation(int cooldownMs = 30000, int maxOffers = 3) : cooldownMs_(cooldownMs), maxOffers_(maxOffers) {}

  Status offer(Color by, int64_t nowMs) {
    if (pending_) return makeError("DRAW_PENDING", "a draw offer is already pending");
    if (nowMs < cooldownUntil_[idx(by)])
      return makeError("DRAW_COOLDOWN", "wait before offering a draw again", static_cast<int>(cooldownUntil_[idx(by)] - nowMs));
    if (offers_[idx(by)] >= maxOffers_) return makeError("DRAW_LIMIT", "draw offer limit reached for this game");
    ++offers_[idx(by)];
    pending_ = by;
    return okStatus();
  }

  // Returns true when the offer was accepted.
  Result<bool> respond(Color by, bool accept, int64_t nowMs) {
    if (!pending_) return makeError("NO_DRAW_OFFER", "there is no draw offer to answer");
    if (*pending_ == by) return makeError("OWN_DRAW_OFFER", "you cannot answer your own offer");
    Color offerer = *pending_;
    pending_.reset();
    if (!accept) cooldownUntil_[idx(offerer)] = nowMs + cooldownMs_;
    return accept;
  }

  void clear() { pending_.reset(); }
  std::optional<Color> pending() const { return pending_; }

 private:
  int cooldownMs_, maxOffers_;
  std::optional<Color> pending_;
  int64_t cooldownUntil_[2] = {0, 0};
  int offers_[2] = {0, 0};
};

struct Room {
  std::string id;
  RoomMode mode = RoomMode::Online;
  RoomState state = RoomState::Waiting;
  Game game;
  TimeControl tc;
  GameClock clock;
  DrawNegotiation draw;
  std::array<std::optional<Seat>, 2> seats;
  std::optional<GameResult> result;
  std::optional<FinishReason> reason;
  int64_t createdMs = 0;
  int64_t finishedMs = 0;
  std::string ownerIp;
  TimerId flagTimer = 0;
  std::optional<Color> rematchOfferBy;
  // engine rooms
  std::optional<int> engineElo;
  JobId engineJob = 0;
  uint64_t engineGen = 0;
  int engineRetries = 0;
  TimerId engineRetryTimer = 0;
  bool engineStalled = false;

  std::optional<Seat>& seat(Color c) { return seats[idx(c)]; }
  const std::optional<Seat>& seat(Color c) const { return seats[idx(c)]; }
  Color engineColor() const { return seats[0] && seats[0]->isEngine ? Color::White : Color::Black; }
};

}  // namespace kc
