#pragma once
// Game aggregate: move list, repetition tracking, cached status, claimable draws.
#include <string>
#include <vector>

#include "domain/position.hpp"
#include "util/result.hpp"

namespace kc {

enum class GameStatus { Active, Check, Checkmate, Stalemate, Insufficient, Fivefold, SeventyFive };

inline const char* statusName(GameStatus s) {
  switch (s) {
    case GameStatus::Active: return "active";
    case GameStatus::Check: return "check";
    case GameStatus::Checkmate: return "checkmate";
    case GameStatus::Stalemate: return "stalemate";
    case GameStatus::Insufficient: return "insufficient";
    case GameStatus::Fivefold: return "fivefold";
    case GameStatus::SeventyFive: return "seventyfive";
  }
  return "active";
}

struct MoveRecord {
  int ply = 0;  // 1-based
  Move move;
  std::string uci;
  std::string san;
};

class Game {
 public:
  Game();
  explicit Game(Position start);

  // Error codes: GAME_OVER, PROMOTION_REQUIRED, ILLEGAL_MOVE
  Result<MoveRecord> apply(Move m);

  const Position& position() const { return positions_.back(); }
  const Position& positionAt(size_t ply) const { return positions_.at(ply); }
  size_t ply() const { return moves_.size(); }
  const std::vector<MoveRecord>& moves() const { return moves_; }
  Color turn() const { return position().sideToMove(); }

  GameStatus status() const { return status_; }  // cached, computed once per move
  bool isTerminal() const;
  int repetitionCount() const;
  bool canClaimThreefold() const { return !isTerminal() && repetitionCount() >= 3; }
  bool canClaimFiftyMove() const { return !isTerminal() && position().halfmoveClock() >= 100; }

  void rewindTo(size_t ply);  // takeback support

 private:
  void recompute();
  std::vector<Position> positions_;
  std::vector<uint64_t> hashes_;
  std::vector<MoveRecord> moves_;
  GameStatus status_ = GameStatus::Active;
};

}  // namespace kc
