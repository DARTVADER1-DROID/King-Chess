#include "domain/game.hpp"
#include "domain/game_clock.hpp"
#include "domain/position.hpp"
#include "kc_test.hpp"

using namespace kc;

static uint64_t perft(const Position& p, int depth) {
  if (depth == 0) return 1;
  auto moves = p.legalMoves();
  if (depth == 1) return moves.size();
  uint64_t n = 0;
  for (const Move& m : moves) { Position q = p; q.makeMove(m); n += perft(q, depth - 1); }
  return n;
}

static uint64_t perftFen(const char* fen, int d) { return perft(Position::fromFen(fen).value(), d); }

TEST(perft_startpos) {
  CHECK_EQ(perftFen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", 1), 20u);
  CHECK_EQ(perftFen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", 3), 8902u);
  CHECK_EQ(perftFen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", 4), 197281u);
}
TEST(perft_kiwipete) {
  const char* f = "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1";
  CHECK_EQ(perftFen(f, 1), 48u);
  CHECK_EQ(perftFen(f, 2), 2039u);
  CHECK_EQ(perftFen(f, 3), 97862u);
}
TEST(perft_position3_endgame_ep) {
  const char* f = "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1";
  CHECK_EQ(perftFen(f, 4), 43238u);
  CHECK_EQ(perftFen(f, 5), 674624u);
}
TEST(perft_position4_promotions) {
  const char* f = "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1";
  CHECK_EQ(perftFen(f, 3), 9467u);
  CHECK_EQ(perftFen(f, 4), 422333u);
}
TEST(perft_position5) {
  const char* f = "rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8";
  CHECK_EQ(perftFen(f, 3), 62379u);
}
TEST(perft_position6) {
  const char* f = "r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10";
  CHECK_EQ(perftFen(f, 3), 89890u);
}

TEST(fen_roundtrip_and_validation) {
  auto p = Position::fromFen("rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq e3 0 1");
  CHECK(p.ok());
  CHECK_EQ(p.value().toFen(), std::string("rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq - 0 1"));  // ep dropped: no capture available
  CHECK(!Position::fromFen("").ok());
  CHECK(!Position::fromFen("8/8/8/8/8/8/8/8 w - - 0 1").ok());                         // no kings
  CHECK(!Position::fromFen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBN w KQkq - 0 1").ok());  // short rank
  CHECK(!Position::fromFen("4k3/8/8/8/8/8/8/4K2R b K - 0 1").ok() == false);          // black to move, white not in check: valid
  CHECK(!Position::fromFen("4k3/4R3/8/8/8/8/8/4K3 w - - 0 1").ok());                  // black king in check while white to move
  CHECK(!Position::fromFen(std::string(200, 'x')).ok());
}

TEST(san_basics) {
  Game g;
  auto mv = [&](const char* u) { auto r = g.apply(*Move::parseUci(u)); CHECK(r.ok()); return r.ok() ? r.value().san : std::string("?"); };
  CHECK_EQ(mv("e2e4"), std::string("e4"));
  CHECK_EQ(mv("e7e5"), std::string("e5"));
  CHECK_EQ(mv("g1f3"), std::string("Nf3"));
  CHECK_EQ(mv("b8c6"), std::string("Nc6"));
  CHECK_EQ(mv("f1b5"), std::string("Bb5"));
  CHECK_EQ(mv("a7a6"), std::string("a6"));
  CHECK_EQ(mv("b5c6"), std::string("Bxc6"));
  CHECK_EQ(mv("d7c6"), std::string("dxc6"));
  CHECK_EQ(mv("e1g1"), std::string("O-O"));
}

TEST(san_disambiguation_and_mate) {
  auto p = Position::fromFen("3k4/8/8/8/8/8/4K3/R6R w - - 0 1").value();
  CHECK_EQ(p.san(*Move::parseUci("a1d1")), std::string("Rad1+"));
  CHECK_EQ(p.san(*Move::parseUci("h1d1")), std::string("Rhd1+"));
  auto m = Position::fromFen("6k1/5ppp/8/8/8/8/8/R5K1 w - - 0 1").value();
  CHECK_EQ(m.san(*Move::parseUci("a1a8")), std::string("Ra8#"));
}

TEST(promotion_required_and_explicit) {
  Game g(Position::fromFen("8/P6k/8/8/8/8/8/K7 w - - 0 1").value());
  auto r = g.apply(*Move::parseUci("a7a8"));
  CHECK(!r.ok());
  if (!r.ok()) CHECK_EQ(r.error().code, std::string("PROMOTION_REQUIRED"));
  auto n = g.apply(*Move::parseUci("a7a8n"));
  CHECK(n.ok());
  if (n.ok()) CHECK_EQ(n.value().san, std::string("a8=N"));
  Game g2;
  auto bad = g2.apply(*Move::parseUci("e2e4q"));  // promotion on a non-promotion move
  CHECK(!bad.ok());
}

TEST(checkmate_stalemate_insufficient) {
  Game fool;
  for (const char* u : {"f2f3", "e7e5", "g2g4", "d8h4"}) CHECK(fool.apply(*Move::parseUci(u)).ok());
  CHECK(fool.status() == GameStatus::Checkmate);
  CHECK(fool.isTerminal());
  CHECK(!fool.apply(*Move::parseUci("a2a3")).ok());
  Game stale(Position::fromFen("7k/5Q2/6K1/8/8/8/8/8 b - - 0 1").value());
  CHECK(stale.status() == GameStatus::Stalemate);
  Game kk(Position::fromFen("8/8/4k3/8/8/3K4/8/8 w - - 0 1").value());
  CHECK(kk.status() == GameStatus::Insufficient);
  Game kbkb(Position::fromFen("8/8/4k3/8/2b5/3K4/4B3/8 w - - 0 1").value());  // bishops on same colour
  CHECK(kbkb.status() == GameStatus::Insufficient);
  Game krk(Position::fromFen("8/8/4k3/8/8/3K4/8/7R w - - 0 1").value());
  CHECK(krk.status() == GameStatus::Active);
}

TEST(repetition_claim_and_fivefold) {
  Game g;
  const char* cycle[] = {"g1f3", "g8f6", "f3g1", "f6g8"};
  for (int i = 0; i < 2; ++i) for (const char* u : cycle) CHECK(g.apply(*Move::parseUci(u)).ok());
  CHECK_EQ(g.repetitionCount(), 3);
  CHECK(g.canClaimThreefold());
  CHECK(!g.isTerminal());  // threefold is a claim, not automatic
  for (int i = 0; i < 2; ++i) for (const char* u : cycle) CHECK(g.apply(*Move::parseUci(u)).ok());
  CHECK(g.status() == GameStatus::Fivefold);
  CHECK(g.isTerminal());
}

TEST(fifty_and_seventyfive_move) {
  Game g(Position::fromFen("4k3/8/8/8/8/8/8/R3K3 w - - 100 80").value());
  CHECK(g.canClaimFiftyMove());
  Game h(Position::fromFen("4k3/8/8/8/8/8/8/R3K3 w - - 150 100").value());
  CHECK(h.status() == GameStatus::SeventyFive);
}

TEST(takeback_rewind) {
  Game g;
  for (const char* u : {"e2e4", "e7e5", "g1f3"}) CHECK(g.apply(*Move::parseUci(u)).ok());
  g.rewindTo(1);
  CHECK_EQ(g.ply(), 1u);
  CHECK(g.turn() == Color::Black);
  CHECK(g.apply(*Move::parseUci("c7c5")).ok());
  CHECK_EQ(g.moves().back().san, std::string("c5"));
}

TEST(clock_increment_and_flag) {
  GameClock c(TimeControl{60000, 2000});
  c.start(Color::White, 1000);
  CHECK_EQ(c.remaining(Color::White, 11000), 50000);
  c.onMove(Color::White, 11000);
  CHECK_EQ(c.remaining(Color::White, 99999), 52000);
  CHECK(c.turn() == Color::Black);
  CHECK(!c.flagged(70000).has_value());
  auto f = c.flagged(11000 + 60000);
  CHECK(f.has_value() && *f == Color::Black);
  GameClock u;
  u.start(Color::White, 0);
  CHECK(!u.flagged(1000000).has_value());
}

TEST_MAIN("domain")
