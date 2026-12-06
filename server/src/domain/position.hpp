#pragma once
// Chess position: legal move generation, FEN, SAN, hashing. No I/O, no third-party types.
#include <array>
#include <string>
#include <string_view>
#include <vector>

#include "domain/types.hpp"
#include "util/result.hpp"

namespace kc {

class Position {
 public:
  static Position startpos();
  static Result<Position> fromFen(std::string_view fen);

  std::string toFen() const;
  Color sideToMove() const { return stm_; }
  int halfmoveClock() const { return halfmove_; }
  int fullmoveNumber() const { return fullmove_; }

  std::vector<Move> legalMoves() const;
  bool isLegal(Move m) const;
  bool isPromotionMove(Square from, Square to) const;  // pawn reaching last rank
  void makeMove(Move m);                               // caller guarantees legality

  bool inCheck() const { return isAttacked(kingSquare(stm_), opposite(stm_)); }
  bool hasLegalMove() const;
  bool isInsufficientMaterial() const;
  uint64_t hash() const;  // placement + side + castling + legal en passant
  std::string san(Move m) const;

  PieceType pieceAt(Square s, Color* color = nullptr) const;

 private:
  Position() = default;
  static constexpr uint8_t kBlack = 8;
  std::array<uint8_t, 64> b_{};
  Color stm_ = Color::White;
  uint8_t castling_ = 0;  // 1 = K, 2 = Q, 4 = k, 8 = q
  int ep_ = -1;           // en passant target square or -1
  int halfmove_ = 0;
  int fullmove_ = 1;

  static PieceType typeOf(uint8_t p) { return static_cast<PieceType>(p & 7); }
  static bool isBlack(uint8_t p) { return (p & kBlack) != 0; }
  static uint8_t make(PieceType t, Color c) { return static_cast<uint8_t>(static_cast<uint8_t>(t) | (c == Color::Black ? kBlack : 0)); }

  Square kingSquare(Color c) const;
  bool isAttacked(Square sq, Color by) const;
  void pseudoMoves(std::vector<Move>& out) const;
  void addPawnMove(std::vector<Move>& out, Square from, Square to) const;
  bool epCapturePossible() const;
};

}  // namespace kc
