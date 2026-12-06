#include "domain/game.hpp"

#include <algorithm>

namespace kc {

Game::Game() : Game(Position::startpos()) {}

Game::Game(Position start) {
  positions_.push_back(std::move(start));
  hashes_.push_back(positions_.back().hash());
  recompute();
}

bool Game::isTerminal() const {
  return status_ != GameStatus::Active && status_ != GameStatus::Check;
}

int Game::repetitionCount() const {
  uint64_t h = hashes_.back();
  return static_cast<int>(std::count(hashes_.begin(), hashes_.end(), h));
}

void Game::recompute() {
  const Position& p = position();
  bool check = p.inCheck();
  if (!p.hasLegalMove()) status_ = check ? GameStatus::Checkmate : GameStatus::Stalemate;
  else if (p.isInsufficientMaterial()) status_ = GameStatus::Insufficient;
  else if (repetitionCount() >= 5) status_ = GameStatus::Fivefold;
  else if (p.halfmoveClock() >= 150) status_ = GameStatus::SeventyFive;
  else status_ = check ? GameStatus::Check : GameStatus::Active;
}

Result<MoveRecord> Game::apply(Move m) {
  if (isTerminal()) return makeError("GAME_OVER", "the game is already over");
  const Position& cur = position();
  if (m.promotion == PieceType::None && cur.isPromotionMove(m.from, m.to) && cur.isLegal(Move{m.from, m.to, PieceType::Queen}))
    return makeError("PROMOTION_REQUIRED", "this move needs a promotion piece");
  if (!cur.isLegal(m)) return makeError("ILLEGAL_MOVE", "illegal move");
  MoveRecord rec;
  rec.ply = static_cast<int>(moves_.size()) + 1;
  rec.move = m;
  rec.uci = m.uci();
  rec.san = cur.san(m);
  Position next = cur;
  next.makeMove(m);
  positions_.push_back(std::move(next));
  hashes_.push_back(positions_.back().hash());
  moves_.push_back(rec);
  recompute();
  return rec;
}

void Game::rewindTo(size_t ply) {
  if (ply >= moves_.size()) return;
  positions_.erase(positions_.begin() + static_cast<long>(ply) + 1, positions_.end());
  hashes_.erase(hashes_.begin() + static_cast<long>(ply) + 1, hashes_.end());
  moves_.erase(moves_.begin() + static_cast<long>(ply), moves_.end());
  recompute();
}

}  // namespace kc
