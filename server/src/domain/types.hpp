#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace kc {

enum class Color : uint8_t { White = 0, Black = 1 };
inline Color opposite(Color c) { return c == Color::White ? Color::Black : Color::White; }
inline int idx(Color c) { return static_cast<int>(c); }
inline const char* colorName(Color c) { return c == Color::White ? "white" : "black"; }

enum class PieceType : uint8_t { None = 0, Pawn = 1, Knight = 2, Bishop = 3, Rook = 4, Queen = 5, King = 6 };

using Square = int8_t;  // a1 = 0 ... h8 = 63
inline int fileOf(Square s) { return s & 7; }
inline int rankOf(Square s) { return s >> 3; }
inline Square makeSquare(int file, int rank) { return static_cast<Square>(rank * 8 + file); }
inline std::string squareName(Square s) { return std::string{static_cast<char>('a' + fileOf(s)), static_cast<char>('1' + rankOf(s))}; }
inline std::optional<Square> parseSquare(std::string_view s) {
  if (s.size() != 2 || s[0] < 'a' || s[0] > 'h' || s[1] < '1' || s[1] > '8') return std::nullopt;
  return makeSquare(s[0] - 'a', s[1] - '1');
}

struct Move {
  Square from = 0;
  Square to = 0;
  PieceType promotion = PieceType::None;

  bool operator==(const Move& o) const { return from == o.from && to == o.to && promotion == o.promotion; }

  std::string uci() const {
    std::string s = squareName(from) + squareName(to);
    switch (promotion) {
      case PieceType::Queen: s.push_back('q'); break;
      case PieceType::Rook: s.push_back('r'); break;
      case PieceType::Bishop: s.push_back('b'); break;
      case PieceType::Knight: s.push_back('n'); break;
      default: break;
    }
    return s;
  }

  static std::optional<Move> parseUci(std::string_view s) {
    if (s.size() != 4 && s.size() != 5) return std::nullopt;
    auto f = parseSquare(s.substr(0, 2));
    auto t = parseSquare(s.substr(2, 2));
    if (!f || !t) return std::nullopt;
    Move m{*f, *t, PieceType::None};
    if (s.size() == 5) {
      switch (s[4]) {
        case 'q': m.promotion = PieceType::Queen; break;
        case 'r': m.promotion = PieceType::Rook; break;
        case 'b': m.promotion = PieceType::Bishop; break;
        case 'n': m.promotion = PieceType::Knight; break;
        default: return std::nullopt;
      }
    }
    return m;
  }
};

}  // namespace kc
