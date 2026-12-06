#include "domain/position.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>

namespace kc {
namespace {

const int kKnight[8][2] = {{1, 2}, {2, 1}, {2, -1}, {1, -2}, {-1, -2}, {-2, -1}, {-2, 1}, {-1, 2}};
const int kKing[8][2] = {{1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}, {0, -1}, {1, -1}};
const int kDiag[4][2] = {{1, 1}, {-1, 1}, {-1, -1}, {1, -1}};
const int kOrtho[4][2] = {{1, 0}, {0, 1}, {-1, 0}, {0, -1}};

inline bool onBoard(int f, int r) { return f >= 0 && f < 8 && r >= 0 && r < 8; }

uint64_t splitmix(uint64_t& x) {
  uint64_t z = (x += 0x9E3779B97F4A7C15ULL);
  z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
  z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
  return z ^ (z >> 31);
}

struct Zobrist {
  uint64_t piece[16][64];
  uint64_t castle[16];
  uint64_t epFile[8];
  uint64_t side;
  Zobrist() {
    uint64_t s = 0x4B494E47434845ULL;
    for (auto& a : piece) for (auto& v : a) v = splitmix(s);
    for (auto& v : castle) v = splitmix(s);
    for (auto& v : epFile) v = splitmix(s);
    side = splitmix(s);
  }
};
const Zobrist& zob() { static const Zobrist z; return z; }

}  // namespace

Position Position::startpos() {
  return fromFen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1").value();
}

PieceType Position::pieceAt(Square s, Color* color) const {
  uint8_t p = b_[static_cast<size_t>(s)];
  if (color && p) *color = isBlack(p) ? Color::Black : Color::White;
  return typeOf(p);
}

Square Position::kingSquare(Color c) const {
  uint8_t k = make(PieceType::King, c);
  for (int i = 0; i < 64; ++i) if (b_[static_cast<size_t>(i)] == k) return static_cast<Square>(i);
  return -1;
}

bool Position::isAttacked(Square sq, Color by) const {
  if (sq < 0) return false;
  int f = fileOf(sq), r = rankOf(sq);
  // pawns: a pawn of colour `by` attacks diagonally forward, so look backwards from sq
  int pr = by == Color::White ? r - 1 : r + 1;
  for (int df : {-1, 1})
    if (onBoard(f + df, pr) && b_[static_cast<size_t>(makeSquare(f + df, pr))] == make(PieceType::Pawn, by)) return true;
  for (auto& d : kKnight)
    if (onBoard(f + d[0], r + d[1]) && b_[static_cast<size_t>(makeSquare(f + d[0], r + d[1]))] == make(PieceType::Knight, by)) return true;
  for (auto& d : kKing)
    if (onBoard(f + d[0], r + d[1]) && b_[static_cast<size_t>(makeSquare(f + d[0], r + d[1]))] == make(PieceType::King, by)) return true;
  for (int pass = 0; pass < 2; ++pass) {
    const int(*dirs)[2] = pass == 0 ? kDiag : kOrtho;
    PieceType slider = pass == 0 ? PieceType::Bishop : PieceType::Rook;
    for (int k = 0; k < 4; ++k) {
      int cf = f + dirs[k][0], cr = r + dirs[k][1];
      while (onBoard(cf, cr)) {
        uint8_t p = b_[static_cast<size_t>(makeSquare(cf, cr))];
        if (p) {
          if (isBlack(p) == (by == Color::Black) && (typeOf(p) == slider || typeOf(p) == PieceType::Queen)) return true;
          break;
        }
        cf += dirs[k][0];
        cr += dirs[k][1];
      }
    }
  }
  return false;
}

void Position::addPawnMove(std::vector<Move>& out, Square from, Square to) const {
  int lastRank = stm_ == Color::White ? 7 : 0;
  if (rankOf(to) == lastRank) {
    for (PieceType t : {PieceType::Queen, PieceType::Rook, PieceType::Bishop, PieceType::Knight}) out.push_back({from, to, t});
  } else {
    out.push_back({from, to, PieceType::None});
  }
}

void Position::pseudoMoves(std::vector<Move>& out) const {
  const Color us = stm_;
  const Color them = opposite(us);
  for (int i = 0; i < 64; ++i) {
    uint8_t p = b_[static_cast<size_t>(i)];
    if (!p || isBlack(p) != (us == Color::Black)) continue;
    Square sq = static_cast<Square>(i);
    int f = fileOf(sq), r = rankOf(sq);
    switch (typeOf(p)) {
      case PieceType::Pawn: {
        int dir = us == Color::White ? 1 : -1;
        int startRank = us == Color::White ? 1 : 6;
        if (onBoard(f, r + dir) && !b_[static_cast<size_t>(makeSquare(f, r + dir))]) {
          addPawnMove(out, sq, makeSquare(f, r + dir));
          if (r == startRank && !b_[static_cast<size_t>(makeSquare(f, r + 2 * dir))]) out.push_back({sq, makeSquare(f, r + 2 * dir), PieceType::None});
        }
        for (int df : {-1, 1}) {
          if (!onBoard(f + df, r + dir)) continue;
          Square t = makeSquare(f + df, r + dir);
          uint8_t q = b_[static_cast<size_t>(t)];
          if (q && isBlack(q) == (them == Color::Black)) addPawnMove(out, sq, t);
          else if (!q && t == ep_) out.push_back({sq, t, PieceType::None});
        }
        break;
      }
      case PieceType::Knight:
      case PieceType::King: {
        bool knight = typeOf(p) == PieceType::Knight;
        for (int k = 0; k < 8; ++k) {
          int nf = f + (knight ? kKnight[k][0] : kKing[k][0]);
          int nr = r + (knight ? kKnight[k][1] : kKing[k][1]);
          if (!onBoard(nf, nr)) continue;
          Square t = makeSquare(nf, nr);
          uint8_t q = b_[static_cast<size_t>(t)];
          if (!q || isBlack(q) == (them == Color::Black)) out.push_back({sq, t, PieceType::None});
        }
        if (!knight) {
          int home = us == Color::White ? 0 : 7;
          if (r == home && f == 4 && !isAttacked(sq, them)) {
            uint8_t kRight = us == Color::White ? 1 : 4, qRight = us == Color::White ? 2 : 8;
            uint8_t rook = make(PieceType::Rook, us);
            if ((castling_ & kRight) && b_[static_cast<size_t>(makeSquare(7, home))] == rook && !b_[static_cast<size_t>(makeSquare(5, home))] &&
                !b_[static_cast<size_t>(makeSquare(6, home))] && !isAttacked(makeSquare(5, home), them))
              out.push_back({sq, makeSquare(6, home), PieceType::None});
            if ((castling_ & qRight) && b_[static_cast<size_t>(makeSquare(0, home))] == rook && !b_[static_cast<size_t>(makeSquare(1, home))] &&
                !b_[static_cast<size_t>(makeSquare(2, home))] && !b_[static_cast<size_t>(makeSquare(3, home))] && !isAttacked(makeSquare(3, home), them))
              out.push_back({sq, makeSquare(2, home), PieceType::None});
          }
        }
        break;
      }
      case PieceType::Bishop:
      case PieceType::Rook:
      case PieceType::Queen: {
        bool diag = typeOf(p) != PieceType::Rook, ortho = typeOf(p) != PieceType::Bishop;
        for (int pass = 0; pass < 2; ++pass) {
          if ((pass == 0 && !diag) || (pass == 1 && !ortho)) continue;
          const int(*dirs)[2] = pass == 0 ? kDiag : kOrtho;
          for (int k = 0; k < 4; ++k) {
            int nf = f + dirs[k][0], nr = r + dirs[k][1];
            while (onBoard(nf, nr)) {
              Square t = makeSquare(nf, nr);
              uint8_t q = b_[static_cast<size_t>(t)];
              if (!q) out.push_back({sq, t, PieceType::None});
              else {
                if (isBlack(q) == (them == Color::Black)) out.push_back({sq, t, PieceType::None});
                break;
              }
              nf += dirs[k][0];
              nr += dirs[k][1];
            }
          }
        }
        break;
      }
      default: break;
    }
  }
}

void Position::makeMove(Move m) {
  uint8_t piece = b_[static_cast<size_t>(m.from)];
  uint8_t captured = b_[static_cast<size_t>(m.to)];
  PieceType type = typeOf(piece);
  Color us = stm_;
  bool pawnMove = type == PieceType::Pawn;
  int newEp = -1;

  if (pawnMove && m.to == ep_ && !captured) {  // en passant capture
    b_[static_cast<size_t>(makeSquare(fileOf(m.to), rankOf(m.from)))] = 0;
    captured = 1;
  }
  b_[static_cast<size_t>(m.from)] = 0;
  b_[static_cast<size_t>(m.to)] = m.promotion != PieceType::None ? make(m.promotion, us) : piece;
  if (type == PieceType::King && std::abs(fileOf(m.to) - fileOf(m.from)) == 2) {
    int rank = rankOf(m.from);
    if (fileOf(m.to) == 6) { b_[static_cast<size_t>(makeSquare(5, rank))] = b_[static_cast<size_t>(makeSquare(7, rank))]; b_[static_cast<size_t>(makeSquare(7, rank))] = 0; }
    else { b_[static_cast<size_t>(makeSquare(3, rank))] = b_[static_cast<size_t>(makeSquare(0, rank))]; b_[static_cast<size_t>(makeSquare(0, rank))] = 0; }
  }
  if (pawnMove && std::abs(rankOf(m.to) - rankOf(m.from)) == 2) newEp = makeSquare(fileOf(m.from), (rankOf(m.from) + rankOf(m.to)) / 2);

  if (type == PieceType::King) castling_ &= us == Color::White ? ~3 : ~12;
  auto clearRook = [&](Square s) {
    if (s == 0) castling_ &= ~2;
    else if (s == 7) castling_ &= ~1;
    else if (s == 56) castling_ &= ~8;
    else if (s == 63) castling_ &= ~4;
  };
  clearRook(m.from);
  clearRook(m.to);

  ep_ = newEp;
  halfmove_ = (pawnMove || captured) ? 0 : halfmove_ + 1;
  if (us == Color::Black) ++fullmove_;
  stm_ = opposite(us);
}

std::vector<Move> Position::legalMoves() const {
  std::vector<Move> pseudo;
  pseudo.reserve(48);
  pseudoMoves(pseudo);
  std::vector<Move> legal;
  legal.reserve(pseudo.size());
  for (const Move& m : pseudo) {
    Position next = *this;
    next.makeMove(m);
    if (!next.isAttacked(next.kingSquare(stm_), opposite(stm_))) legal.push_back(m);
  }
  return legal;
}

bool Position::hasLegalMove() const { return !legalMoves().empty(); }

bool Position::isLegal(Move m) const {
  auto moves = legalMoves();
  return std::find(moves.begin(), moves.end(), m) != moves.end();
}

bool Position::isPromotionMove(Square from, Square to) const {
  uint8_t p = b_[static_cast<size_t>(from)];
  if (!p || typeOf(p) != PieceType::Pawn || isBlack(p) != (stm_ == Color::Black)) return false;
  return rankOf(to) == (stm_ == Color::White ? 7 : 0);
}

bool Position::epCapturePossible() const {
  if (ep_ < 0) return false;
  for (const Move& m : legalMoves())
    if (m.to == ep_ && typeOf(b_[static_cast<size_t>(m.from)]) == PieceType::Pawn && fileOf(m.from) != fileOf(m.to)) return true;
  return false;
}

bool Position::isInsufficientMaterial() const {
  int minors = 0, bishops = 0;
  int bishopColors[2] = {0, 0};
  for (int i = 0; i < 64; ++i) {
    PieceType t = typeOf(b_[static_cast<size_t>(i)]);
    if (t == PieceType::None || t == PieceType::King) continue;
    if (t == PieceType::Pawn || t == PieceType::Rook || t == PieceType::Queen) return false;
    ++minors;
    if (t == PieceType::Bishop) { ++bishops; ++bishopColors[(fileOf(static_cast<Square>(i)) + rankOf(static_cast<Square>(i))) & 1]; }
  }
  if (minors <= 1) return true;
  return bishops == minors && (bishopColors[0] == 0 || bishopColors[1] == 0);
}

uint64_t Position::hash() const {
  const Zobrist& z = zob();
  uint64_t h = 0;
  for (int i = 0; i < 64; ++i)
    if (b_[static_cast<size_t>(i)]) h ^= z.piece[b_[static_cast<size_t>(i)]][i];
  h ^= z.castle[castling_];
  if (stm_ == Color::Black) h ^= z.side;
  if (epCapturePossible()) h ^= z.epFile[fileOf(static_cast<Square>(ep_))];
  return h;
}

std::string Position::toFen() const {
  std::string s;
  for (int r = 7; r >= 0; --r) {
    int empty = 0;
    for (int f = 0; f < 8; ++f) {
      uint8_t p = b_[static_cast<size_t>(makeSquare(f, r))];
      if (!p) { ++empty; continue; }
      if (empty) { s += std::to_string(empty); empty = 0; }
      static const char* letters = " pnbrqk";
      char c = letters[static_cast<int>(typeOf(p))];
      s.push_back(isBlack(p) ? c : static_cast<char>(std::toupper(c)));
    }
    if (empty) s += std::to_string(empty);
    if (r) s.push_back('/');
  }
  s += stm_ == Color::White ? " w " : " b ";
  if (!castling_) s.push_back('-');
  else {
    if (castling_ & 1) s.push_back('K');
    if (castling_ & 2) s.push_back('Q');
    if (castling_ & 4) s.push_back('k');
    if (castling_ & 8) s.push_back('q');
  }
  s.push_back(' ');
  s += epCapturePossible() ? squareName(static_cast<Square>(ep_)) : "-";
  s += " " + std::to_string(halfmove_) + " " + std::to_string(fullmove_);
  return s;
}

Result<Position> Position::fromFen(std::string_view fen) {
  auto bad = [](const char* why) { return makeError("INVALID_FEN", why); };
  if (fen.empty() || fen.size() > 128) return bad("FEN length out of range");
  std::vector<std::string_view> f;
  size_t i = 0;
  while (i < fen.size()) {
    while (i < fen.size() && fen[i] == ' ') ++i;
    size_t j = i;
    while (j < fen.size() && fen[j] != ' ') ++j;
    if (j > i) f.push_back(fen.substr(i, j - i));
    i = j;
  }
  if (f.size() < 4 || f.size() > 6) return bad("FEN needs 4 to 6 fields");

  Position p;
  int rank = 7, file = 0;
  for (char c : f[0]) {
    if (c == '/') {
      if (file != 8 || rank == 0) return bad("bad rank layout");
      --rank; file = 0;
    } else if (c >= '1' && c <= '8') {
      file += c - '0';
      if (file > 8) return bad("rank too long");
    } else {
      PieceType t;
      switch (std::tolower(static_cast<unsigned char>(c))) {
        case 'p': t = PieceType::Pawn; break;
        case 'n': t = PieceType::Knight; break;
        case 'b': t = PieceType::Bishop; break;
        case 'r': t = PieceType::Rook; break;
        case 'q': t = PieceType::Queen; break;
        case 'k': t = PieceType::King; break;
        default: return bad("unknown piece");
      }
      if (file >= 8) return bad("rank too long");
      p.b_[static_cast<size_t>(makeSquare(file, rank))] = make(t, std::isupper(static_cast<unsigned char>(c)) ? Color::White : Color::Black);
      ++file;
    }
  }
  if (rank != 0 || file != 8) return bad("incomplete board");

  if (f[1] == "w") p.stm_ = Color::White;
  else if (f[1] == "b") p.stm_ = Color::Black;
  else return bad("bad side to move");

  int kings[2] = {0, 0};
  for (int sq = 0; sq < 64; ++sq) {
    uint8_t pc = p.b_[static_cast<size_t>(sq)];
    if (typeOf(pc) == PieceType::King) ++kings[isBlack(pc) ? 1 : 0];
    if (typeOf(pc) == PieceType::Pawn && (rankOf(static_cast<Square>(sq)) == 0 || rankOf(static_cast<Square>(sq)) == 7)) return bad("pawn on back rank");
  }
  if (kings[0] != 1 || kings[1] != 1) return bad("each side needs exactly one king");

  if (f[2] != "-") {
    for (char c : f[2]) {
      if (c == 'K') p.castling_ |= 1;
      else if (c == 'Q') p.castling_ |= 2;
      else if (c == 'k') p.castling_ |= 4;
      else if (c == 'q') p.castling_ |= 8;
      else return bad("bad castling field");
    }
    // drop rights that do not match the board
    auto at = [&](int fl, int rk) { return p.b_[static_cast<size_t>(makeSquare(fl, rk))]; };
    if (at(4, 0) != make(PieceType::King, Color::White)) p.castling_ &= ~3;
    if (at(4, 7) != make(PieceType::King, Color::Black)) p.castling_ &= ~12;
    if (at(7, 0) != make(PieceType::Rook, Color::White)) p.castling_ &= ~1;
    if (at(0, 0) != make(PieceType::Rook, Color::White)) p.castling_ &= ~2;
    if (at(7, 7) != make(PieceType::Rook, Color::Black)) p.castling_ &= ~4;
    if (at(0, 7) != make(PieceType::Rook, Color::Black)) p.castling_ &= ~8;
  }

  if (f[3] != "-") {
    auto sq = parseSquare(f[3]);
    if (!sq) return bad("bad en passant square");
    int expectRank = p.stm_ == Color::White ? 5 : 2;
    if (rankOf(*sq) != expectRank) return bad("en passant rank does not match side to move");
    p.ep_ = *sq;
  }

  auto number = [&](std::string_view s, int& out, int lo, int hi) {
    int v = 0;
    auto r = std::from_chars(s.data(), s.data() + s.size(), v);
    if (r.ec != std::errc() || r.ptr != s.data() + s.size() || v < lo || v > hi) return false;
    out = v;
    return true;
  };
  if (f.size() >= 5 && !number(f[4], p.halfmove_, 0, 1000)) return bad("bad halfmove clock");
  if (f.size() == 6 && !number(f[5], p.fullmove_, 1, 10000)) return bad("bad fullmove number");

  // the side that just moved must not be in check
  if (p.isAttacked(p.kingSquare(opposite(p.stm_)), p.stm_)) return bad("side not to move is in check");
  return p;
}

std::string Position::san(Move m) const {
  uint8_t piece = b_[static_cast<size_t>(m.from)];
  PieceType type = typeOf(piece);
  std::string out;
  bool capture = b_[static_cast<size_t>(m.to)] != 0 || (type == PieceType::Pawn && m.to == ep_);
  if (type == PieceType::King && std::abs(fileOf(m.to) - fileOf(m.from)) == 2) {
    out = fileOf(m.to) == 6 ? "O-O" : "O-O-O";
  } else if (type == PieceType::Pawn) {
    if (capture) { out.push_back(static_cast<char>('a' + fileOf(m.from))); out.push_back('x'); }
    out += squareName(m.to);
    if (m.promotion != PieceType::None) { out.push_back('='); out.push_back(static_cast<char>(std::toupper("  NBRQ"[static_cast<int>(m.promotion)]))); }
  } else {
    out.push_back(" PNBRQK"[static_cast<int>(type)]);
    bool sameTarget = false, sameFile = false, sameRank = false;
    for (const Move& o : legalMoves()) {
      if (o.to != m.to || o.from == m.from || typeOf(b_[static_cast<size_t>(o.from)]) != type) continue;
      sameTarget = true;
      if (fileOf(o.from) == fileOf(m.from)) sameFile = true;
      if (rankOf(o.from) == rankOf(m.from)) sameRank = true;
    }
    if (sameTarget) {
      if (!sameFile) out.push_back(static_cast<char>('a' + fileOf(m.from)));
      else if (!sameRank) out.push_back(static_cast<char>('1' + rankOf(m.from)));
      else out += squareName(m.from);
    }
    if (capture) out.push_back('x');
    out += squareName(m.to);
  }
  Position next = *this;
  next.makeMove(m);
  if (next.inCheck()) out.push_back(next.hasLegalMove() ? '+' : '#');
  return out;
}

}  // namespace kc
