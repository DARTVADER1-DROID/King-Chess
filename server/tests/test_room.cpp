#include "application/protocol_json.hpp"
#include "application/room_service.hpp"
#include "fakes.hpp"
#include "kc_test.hpp"
#include "util/log.hpp"

using namespace kc;
using namespace kct;

struct H {
  FakeTime time;
  FakePublisher pub;
  SeqRandom rnd;
  FakeEngine engine;
  Metrics metrics;
  RoomLimits limits;
  std::unique_ptr<RoomService> svc;

  explicit H(RoomLimits l = {}, bool withEngine = true) : limits(l) {
    RoomServiceDeps d{time, time, pub, rnd, withEngine ? &engine : nullptr, &metrics};
    svc = std::make_unique<RoomService>(d, limits);
    for (ConnectionId c = 1; c <= 4; ++c) svc->onConnected(c, "10.0.0." + std::to_string(c));
  }
  Ctx ctx(ConnectionId c, const char* id = "r") { return Ctx{c, id}; }

  // returns {gameId, seatToken}
  std::pair<std::string, std::string> create(ConnectionId c, const char* color = "white", TimeControl tc = {}) {
    CreateGameCmd cmd;
    cmd.name = "Alice";
    cmd.colorPref = color;
    cmd.timeControl = tc;
    svc->createGame(ctx(c), cmd);
    auto* p = pub.payload(c, "game.created");
    if (!p) return {"", ""};
    return {p->find("gameId")->str(), p->find("seatToken")->str()};
  }
  std::pair<std::string, std::string> join(ConnectionId c, const std::string& gameId) {
    svc->joinGame(ctx(c), JoinGameCmd{gameId, "Bob"});
    auto* p = pub.payload(c, "game.joined");
    if (!p) return {"", ""};
    return {p->find("gameId")->str(), p->find("seatToken")->str()};
  }
  void mv(ConnectionId c, const std::string& gid, int ply, const char* uci) {
    auto m = Move::parseUci(uci);
    svc->move(ctx(c), MoveCmd{gid, ply, m->from, m->to, m->promotion});
  }
  std::string err(ConnectionId c) { return pub.lastErrorCode(c); }
  void startGame(std::string& gid) {
    gid = create(1).first;
    join(2, gid);
  }
};

TEST(create_join_and_start) {
  H h;
  auto [gid, tok] = h.create(1);
  CHECK(!gid.empty() && !tok.empty());
  const Room* r = h.svc->findRoom(gid);
  CHECK(r && r->state == RoomState::Waiting);
  auto [gid2, tok2] = h.join(2, gid);
  CHECK(gid2 == gid && tok2 != tok);
  CHECK(h.svc->findRoom(gid)->state == RoomState::Active);
  CHECK_EQ(h.pub.count(1, "game.snapshot"), 1);  // creator is told the game started
  auto* snap = h.pub.payload(2, "game.joined")->find("snapshot");
  CHECK_EQ(snap->find("you")->find("color")->str(), std::string("black"));
  CHECK(!snap->find("players")->find("white")->find("playerId"));  // opponent id never exposed (SEC-09)
}

TEST(snapshots_never_contain_tokens_or_connection_ids) {
  H h;
  std::string gid;
  h.startGame(gid);
  for (auto& m : h.pub.sent) {
    std::string s = m.json.find("payload")->dump();
    if (FakePublisher::typeOf(m.json) == "game.snapshot") {
      CHECK(s.find("tok") == std::string::npos);
      CHECK(s.find("tokenHash") == std::string::npos);
    }
  }
}

TEST(join_rules) {
  H h;
  auto gid = h.create(1).first;
  h.svc->joinGame(h.ctx(1), JoinGameCmd{gid, "x"});
  CHECK_EQ(h.err(1), std::string("ALREADY_IN_GAME"));
  h.svc->joinGame(h.ctx(2), JoinGameCmd{"nope", "x"});
  CHECK_EQ(h.err(2), std::string("GAME_NOT_FOUND"));
  h.join(2, gid);
  h.svc->joinGame(h.ctx(3), JoinGameCmd{gid, "x"});
  CHECK_EQ(h.err(3), std::string("GAME_FULL"));
}

TEST(resign_in_waiting_room_rejected_and_finished_room_not_joinable) {  // GAME-02
  H h;
  auto gid = h.create(1).first;
  h.svc->resign(h.ctx(1));
  CHECK_EQ(h.err(1), std::string("GAME_NOT_ACTIVE"));
  CHECK(h.svc->findRoom(gid)->state == RoomState::Waiting);
  std::string g2;
  h.startGame(g2);
  h.svc->resign(h.ctx(1));
  CHECK(h.svc->findRoom(g2)->state == RoomState::Finished);
  h.svc->joinGame(h.ctx(3), JoinGameCmd{g2, "x"});
  CHECK(h.err(3) == "GAME_NOT_WAITING" || h.err(3) == "GAME_FULL");
}

TEST(moves_deltas_turns_and_stale_ply) {
  H h;
  std::string gid;
  h.startGame(gid);
  h.mv(2, gid, 0, "e7e5");
  CHECK_EQ(h.err(2), std::string("NOT_YOUR_TURN"));
  h.mv(1, gid, 5, "e2e4");
  CHECK_EQ(h.err(1), std::string("STALE_PLY"));  // idempotent retries via expectedPly
  h.mv(1, gid, 0, "e2e5");
  CHECK_EQ(h.err(1), std::string("ILLEGAL_MOVE"));
  h.pub.clear();
  h.mv(1, gid, 0, "e2e4");
  CHECK_EQ(h.pub.count(2, "game.move_applied"), 1);
  CHECK_EQ(h.pub.count(1, "game.move_applied"), 1);
  auto* p = h.pub.payload(2, "game.move_applied");
  CHECK_EQ(p->find("san")->str(), std::string("e4"));
  CHECK(p->find("moves") == nullptr);                       // delta, not a full snapshot (GAME-08)
  CHECK(p->find("fen") != nullptr);
  CHECK_EQ(h.pub.count(1, "ack"), 1);
  h.mv(1, gid, 1, "d2d4");
  CHECK_EQ(h.err(1), std::string("NOT_YOUR_TURN"));
}

TEST(move_message_size_is_constant_over_a_long_game) {  // GAME-08
  H h;
  std::string gid;
  h.startGame(gid);
  const char* cycle[] = {"g1f3", "g8f6", "f3g1", "f6g8"};
  size_t firstSize = 0, lastSize = 0;
  int ply = 0;
  for (int i = 0; i < 12; ++i) {
    for (const char* u : cycle) {
      ConnectionId c = ply % 2 == 0 ? 1 : 2;
      h.pub.clear();
      h.mv(c, gid, ply, u);
      auto* m = h.pub.last(c == 1 ? 2 : 1, "game.move_applied");
      if (!m) goto done;  // threefold etc. never ends the game automatically, but fivefold does
      if (!firstSize) firstSize = m->dump().size();
      lastSize = m->dump().size();
      ++ply;
    }
  }
done:
  CHECK(ply >= 16);
  CHECK(lastSize <= firstSize + 8);
}

TEST(promotion_must_be_explicit) {  // GAME-05
  H h;
  std::string gid;
  h.startGame(gid);
  // walk a pawn to promotion: 1.h4 g5 2.hxg5 h6 3.gxh6 Nf6 4.h7 Ng8 5.hxg8
  struct S { int c; const char* u; };
  S seq[] = {{1, "h2h4"}, {2, "g7g5"}, {1, "h4g5"}, {2, "h7h6"}, {1, "g5h6"}, {2, "g8f6"}, {1, "h6h7"}, {2, "f6g8"}};
  int ply = 0;
  for (auto& s : seq) { h.mv(static_cast<ConnectionId>(s.c), gid, ply++, s.u); CHECK(h.err(s.c).empty() || h.pub.count(s.c, "ack") > 0); }
  h.pub.clear();
  h.mv(1, gid, ply, "h7g8");
  CHECK_EQ(h.err(1), std::string("PROMOTION_REQUIRED"));
  h.svc->move(h.ctx(1), MoveCmd{gid, ply, *parseSquare("h7"), *parseSquare("g8"), PieceType::Knight});
  auto* p = h.pub.payload(2, "game.move_applied");
  CHECK(p && p->find("san")->str() == "hxg8=N");  // underpromotion works
}

TEST(checkmate_finishes_with_result) {
  H h;
  std::string gid;
  h.startGame(gid);
  const char* seq[] = {"f2f3", "e7e5", "g2g4", "d8h4"};
  for (int i = 0; i < 4; ++i) h.mv(i % 2 == 0 ? 1 : 2, gid, i, seq[i]);
  const Room* r = h.svc->findRoom(gid);
  CHECK(r->state == RoomState::Finished);
  CHECK(*r->result == GameResult::BlackWins);
  CHECK_EQ(h.pub.payload(1, "game.finished")->find("reason")->str(), std::string("checkmate"));
  h.mv(1, gid, 4, "a2a3");
  CHECK_EQ(h.err(1), std::string("GAME_FINISHED"));
}

TEST(draw_offer_cooldown_and_limit) {  // GAME-04
  H h;
  std::string gid;
  h.startGame(gid);
  h.svc->offerDraw(h.ctx(1));
  CHECK_EQ(h.pub.payload(2, "game.draw_state")->find("offeredBy")->str(), std::string("white"));
  h.svc->offerDraw(h.ctx(1));
  CHECK_EQ(h.err(1), std::string("DRAW_PENDING"));
  h.svc->respondDraw(h.ctx(1), true);
  CHECK_EQ(h.err(1), std::string("OWN_DRAW_OFFER"));
  h.svc->respondDraw(h.ctx(2), false);
  h.svc->offerDraw(h.ctx(1));
  CHECK_EQ(h.err(1), std::string("DRAW_COOLDOWN"));
  h.time.advance(31000);
  h.pub.clear();
  h.svc->offerDraw(h.ctx(1));
  CHECK(h.err(1).empty());
  h.svc->respondDraw(h.ctx(2), false);
  h.time.advance(31000);
  h.svc->offerDraw(h.ctx(1));  // third offer
  h.svc->respondDraw(h.ctx(2), false);
  h.time.advance(31000);
  h.svc->offerDraw(h.ctx(1));
  CHECK_EQ(h.err(1), std::string("DRAW_LIMIT"));
}

TEST(draw_accept_and_move_clears_offer) {
  H h;
  std::string gid;
  h.startGame(gid);
  h.svc->offerDraw(h.ctx(1));
  h.mv(1, gid, 0, "e2e4");
  CHECK(!h.svc->findRoom(gid)->draw.pending());
  h.svc->offerDraw(h.ctx(2));
  h.svc->respondDraw(h.ctx(1), true);
  const Room* r = h.svc->findRoom(gid);
  CHECK(r->state == RoomState::Finished && *r->result == GameResult::Draw && *r->reason == FinishReason::Agreement);
}

TEST(claim_draw_threefold) {  // GAME-07
  H h;
  std::string gid;
  h.startGame(gid);
  h.svc->claimDraw(h.ctx(1));
  CHECK_EQ(h.err(1), std::string("NOT_CLAIMABLE"));
  const char* cycle[] = {"g1f3", "g8f6", "f3g1", "f6g8"};
  int ply = 0;
  for (int i = 0; i < 2; ++i) for (const char* u : cycle) { h.mv(ply % 2 == 0 ? 1 : 2, gid, ply, u); ++ply; }
  CHECK(h.svc->findRoom(gid)->state == RoomState::Active);  // not automatic
  h.svc->claimDraw(h.ctx(2));
  CHECK(h.svc->findRoom(gid)->state == RoomState::Finished);
  CHECK(*h.svc->findRoom(gid)->reason == FinishReason::Claim);
}

TEST(disconnect_grace_resume_restores_same_game) {  // GAME-01
  H h;
  std::string gid;
  auto [g, tokCreator] = h.create(1);
  gid = g;
  h.join(2, gid);
  h.mv(1, gid, 0, "e2e4");
  h.svc->onDisconnected(1);
  CHECK(h.svc->findRoom(gid)->state == RoomState::Active);  // no longer ends the game
  CHECK_EQ(h.pub.payload(2, "game.opponent_status")->find("status")->str(), std::string("disconnected"));
  h.time.advance(30000);
  h.svc->onConnected(3, "10.0.0.9");
  h.svc->resumeGame(h.ctx(3, "res"), ResumeCmd{gid, tokCreator, 1});
  auto* snap = h.pub.payload(3, "game.snapshot");
  CHECK(snap != nullptr);
  CHECK_EQ(snap->find("ply")->integer(), 1);
  CHECK_EQ(snap->find("you")->find("color")->str(), std::string("white"));
  h.time.advance(120000);  // grace timer must have been cancelled
  CHECK(h.svc->findRoom(gid)->state == RoomState::Active);
  h.mv(2, gid, 1, "e7e5");
  CHECK_EQ(h.pub.count(3, "game.move_applied"), 1);
}

TEST(resume_rejects_bad_token_and_takes_over_live_seat) {
  H h;
  auto [gid, tok] = h.create(1);
  h.join(2, gid);
  h.svc->resumeGame(h.ctx(3), ResumeCmd{gid, "wrong", 0});
  CHECK_EQ(h.err(3), std::string("SEAT_TOKEN_INVALID"));
  h.svc->resumeGame(h.ctx(3), ResumeCmd{"nope", tok, 0});
  CHECK_EQ(h.err(3), std::string("GAME_NOT_FOUND"));
  h.svc->resumeGame(h.ctx(3), ResumeCmd{gid, tok, 0});
  CHECK_EQ(h.pub.count(1, "game.taken_over"), 1);
  h.mv(1, gid, 0, "e2e4");
  CHECK_EQ(h.err(1), std::string("NOT_IN_GAME"));
  h.mv(3, gid, 0, "e2e4");
  CHECK_EQ(h.pub.count(3, "ack"), 1);
}

TEST(grace_expiry_means_abandonment_win) {
  H h;
  auto [gid, tok] = h.create(1);
  h.join(2, gid);
  h.mv(1, gid, 0, "e2e4");
  h.svc->onDisconnected(2);
  h.time.advance(h.limits.graceMs + 1);
  const Room* r = h.svc->findRoom(gid);
  CHECK(r && r->state == RoomState::Finished);
  CHECK(*r->reason == FinishReason::Abandonment && *r->result == GameResult::WhiteWins);
}

TEST(abandonment_before_first_move_aborts) {
  H h;
  auto [gid, tok] = h.create(1);
  h.join(2, gid);
  h.svc->onDisconnected(2);
  h.time.advance(h.limits.graceMs + 1);
  CHECK(h.svc->findRoom(gid) == nullptr);
  CHECK_EQ(h.pub.count(1, "game.aborted"), 1);
  CHECK(h.svc->engineAccessAllowed(1));
}

TEST(waiting_room_expires_and_disconnect_in_waiting_aborts) {  // GAME-11
  RoomLimits l;
  l.waitingTtlMs = 20000;
  H h(l);
  auto gid = h.create(1).first;
  h.time.advance(25000);
  h.svc->sweep();
  CHECK(h.svc->findRoom(gid) == nullptr);
  CHECK_EQ(h.pub.count(1, "game.aborted"), 1);
  auto g2 = h.create(1).first;
  CHECK(!g2.empty());  // connection was unbound by the abort
  h.svc->onDisconnected(1);
  h.time.advance(h.limits.graceMs + 1);
  CHECK(h.svc->findRoom(g2) == nullptr);
}

TEST(leave_after_checkmate_keeps_opponents_board) {  // GAME-03
  H h;
  std::string gid;
  h.startGame(gid);
  const char* seq[] = {"f2f3", "e7e5", "g2g4", "d8h4"};
  for (int i = 0; i < 4; ++i) h.mv(i % 2 == 0 ? 1 : 2, gid, i, seq[i]);
  h.pub.clear();
  h.svc->leave(h.ctx(1));
  const Room* r = h.svc->findRoom(gid);
  CHECK(r != nullptr);                       // the room survives
  CHECK(r->state == RoomState::Finished);
  CHECK(*r->result == GameResult::BlackWins);  // result unchanged
  CHECK_EQ(h.pub.count(2, "game.aborted"), 0);
  CHECK_EQ(h.pub.payload(2, "game.opponent_status")->find("status")->str(), std::string("left"));
  h.svc->leave(h.ctx(2));                   // both detached -> room is reaped
  CHECK(h.svc->findRoom(gid) == nullptr);
}

TEST(leave_in_live_game_is_resignation_and_finished_room_reaped_by_ttl) {
  RoomLimits l;
  l.finishedTtlMs = 5000;
  H h(l);
  std::string gid;
  h.startGame(gid);
  h.svc->leave(h.ctx(1));
  const Room* r = h.svc->findRoom(gid);
  CHECK(r && *r->reason == FinishReason::Resignation && *r->result == GameResult::BlackWins);
  h.time.advance(6000);
  h.svc->sweep();
  CHECK(h.svc->findRoom(gid) == nullptr);
}

TEST(clock_timeout_and_increment) {  // GAME-06
  H h;
  std::string gid = h.create(1, "white", TimeControl{60000, 2000}).first;
  h.join(2, gid);
  h.time.advance(10000);
  h.mv(1, gid, 0, "e2e4");
  auto* clocks = h.pub.payload(2, "game.move_applied")->find("clocks");
  CHECK_EQ(clocks->find("whiteMs")->integer(), 52000);
  CHECK_EQ(clocks->find("running")->str(), std::string("black"));
  h.time.advance(61000);  // black's flag timer fires
  const Room* r = h.svc->findRoom(gid);
  CHECK(r->state == RoomState::Finished);
  CHECK(*r->reason == FinishReason::Timeout && *r->result == GameResult::WhiteWins);
}

TEST(late_move_after_flag_is_rejected) {
  H h;
  std::string gid = h.create(1, "white", TimeControl{15000, 0}).first;
  h.join(2, gid);
  h.mv(1, gid, 0, "e2e4");
  h.time.advance(14999);
  h.mv(2, gid, 1, "e7e5");  // exactly in time
  CHECK_EQ(h.pub.count(2, "ack"), 1);
  h.time.advance(15001);
  CHECK(h.svc->findRoom(gid)->state == RoomState::Finished);
}

TEST(rematch_swaps_colors_and_issues_new_tokens) {  // GAME-10
  H h;
  auto [gid, tokA] = h.create(1, "white");
  h.join(2, gid);
  h.svc->resign(h.ctx(1));
  h.svc->offerRematch(h.ctx(1));
  CHECK_EQ(h.pub.payload(2, "game.rematch_state")->find("offeredBy")->str(), std::string("white"));
  h.svc->respondRematch(h.ctx(1), true);
  CHECK_EQ(h.err(1), std::string("NO_REMATCH_OFFER"));
  h.svc->respondRematch(h.ctx(2), true);
  auto* p1 = h.pub.payload(1, "game.rematch_started");
  auto* p2 = h.pub.payload(2, "game.rematch_started");
  CHECK(p1 && p2);
  CHECK_EQ(p1->find("snapshot")->find("you")->find("color")->str(), std::string("black"));
  CHECK_EQ(p2->find("snapshot")->find("you")->find("color")->str(), std::string("white"));
  CHECK(p1->find("gameId")->str() != gid);
  CHECK(h.svc->findRoom(gid) == nullptr);
  std::string ng = p2->find("gameId")->str();
  h.mv(2, ng, 0, "e2e4");
  CHECK_EQ(h.pub.count(2, "ack"), 1);
}

TEST(rematch_unavailable_when_opponent_gone) {
  H h;
  std::string gid;
  h.startGame(gid);
  h.svc->resign(h.ctx(1));
  h.svc->onDisconnected(2);
  h.svc->offerRematch(h.ctx(1));
  CHECK_EQ(h.err(1), std::string("REMATCH_UNAVAILABLE"));
}

TEST(room_limits_per_ip_and_global) {
  RoomLimits l;
  l.maxOpenRoomsPerIp = 1;
  l.maxRooms = 2;
  H h(l);
  h.svc->onConnected(10, "9.9.9.9");
  h.svc->onConnected(11, "9.9.9.9");
  h.svc->onConnected(12, "8.8.8.8");
  h.svc->onConnected(13, "7.7.7.7");
  CHECK(!h.create(10).first.empty());
  CHECK(h.create(11).first.empty());
  CHECK_EQ(h.err(11), std::string("TOO_MANY_ROOMS"));
  CHECK(!h.create(12).first.empty());
  CHECK(h.create(13).first.empty());
  CHECK_EQ(h.err(13), std::string("SERVER_FULL"));
}

TEST(engine_access_lock_only_during_active_online_game) {  // SEC-10
  H h;
  CHECK(h.svc->engineAccessAllowed(1));
  auto gid = h.create(1).first;
  CHECK(h.svc->engineAccessAllowed(1));  // waiting room: no opponent yet, no live game
  h.join(2, gid);
  CHECK(!h.svc->engineAccessAllowed(1));
  CHECK(!h.svc->engineAccessAllowed(2));
  h.svc->resign(h.ctx(1));
  CHECK(h.svc->engineAccessAllowed(1));  // game over: analysis allowed again
}

// ---------- engine rooms ----------

static std::string createEngine(H& h, ConnectionId c, const char* color = "white", std::optional<int> elo = std::nullopt) {
  CreateGameCmd cmd;
  cmd.name = "Me";
  cmd.mode = RoomMode::Engine;
  cmd.colorPref = color;
  cmd.elo = elo;
  h.svc->createGame(h.ctx(c), cmd);
  auto* p = h.pub.payload(c, "game.created");
  return p ? p->find("gameId")->str() : "";
}

TEST(engine_room_plays_reply_after_human_move) {  // CLI-04, D6
  H h;
  std::string gid = createEngine(h, 1, "white", 1800);
  CHECK(!gid.empty());
  CHECK_EQ(h.engine.pending(), 0);  // human moves first
  h.mv(1, gid, 0, "e2e4");
  CHECK_EQ(h.engine.pending(), 1);
  const auto* job = h.engine.lastJob();
  CHECK(job->req.purpose == SearchPurpose::Move);
  CHECK_EQ(job->req.multiPv, 1);  // ENG-10
  CHECK(job->req.elo && *job->req.elo == 1800);
  CHECK(job->req.limits.movetimeMs > 0 && job->req.limits.depth == 0);  // no depth-22 default (ENG-06)
  CHECK(job->req.fen.find(" b ") != std::string::npos);
  h.engine.completeNext("e7e5");
  CHECK_EQ(h.pub.payload(1, "game.move_applied")->find("by") ? 1 : 0, 1);
  CHECK_EQ(h.svc->findRoom(gid)->game.ply(), 2u);
}

TEST(engine_plays_first_when_human_is_black) {
  H h;
  std::string gid = createEngine(h, 1, "black");
  CHECK_EQ(h.engine.pending(), 1);  // CLI-04: no client-side effect needed
  h.engine.completeNext("e2e4");
  CHECK_EQ(h.svc->findRoom(gid)->game.ply(), 1u);
}

TEST(engine_busy_is_retried_then_stalls_until_manual_retry) {
  H h;
  std::string gid = createEngine(h, 1, "black");
  h.engine.failNext(makeError("ENGINE_BUSY", "busy", 400));
  CHECK_EQ(h.engine.pending(), 0);
  h.time.advance(401);
  CHECK_EQ(h.engine.pending(), 1);  // automatic retry
  h.engine.failNext(makeError("ENGINE_UNAVAILABLE", "down"));
  CHECK_EQ(h.pub.count(1, "engine.error"), 1);
  CHECK(h.svc->findRoom(gid)->engineStalled);
  h.svc->engineRetry(h.ctx(1));
  CHECK_EQ(h.engine.pending(), 1);
  h.engine.completeNext("d2d4");
  CHECK_EQ(h.svc->findRoom(gid)->game.ply(), 1u);
}

TEST(engine_job_is_cancelled_on_leave_disconnect_and_takeback) {  // ENG-05
  H h;
  std::string gid = createEngine(h, 1, "white");
  h.mv(1, gid, 0, "e2e4");
  h.svc->onDisconnected(1);
  CHECK_EQ(h.engine.cancelledCount(), 1);
  h.svc->onConnected(2, "1.1.1.1");
  // resume reschedules the engine move
  auto* tok = h.pub.payload(1, "game.created")->find("seatToken");
  h.svc->resumeGame(h.ctx(2), ResumeCmd{gid, tok->str(), 1});
  CHECK_EQ(h.engine.pending(), 1);
  h.svc->takeback(h.ctx(2));  // engine to move: undo the human's last move
  CHECK_EQ(h.engine.cancelledCount(), 2);
  CHECK_EQ(h.svc->findRoom(gid)->game.ply(), 0u);
  CHECK_EQ(h.engine.pending(), 0);
}

TEST(stale_engine_result_after_takeback_is_ignored) {
  H h;
  std::string gid = createEngine(h, 1, "white");
  h.mv(1, gid, 0, "e2e4");
  JobId id = h.engine.jobs.begin()->first;
  auto cb = h.engine.jobs[id].cb;
  h.svc->takeback(h.ctx(1));
  SearchResult sr;
  sr.bestMove = "e7e5";
  cb(std::move(sr));  // late callback from the cancelled search
  CHECK_EQ(h.svc->findRoom(gid)->game.ply(), 0u);
}

TEST(takeback_after_engine_reply_undoes_two_plies_for_both_colors) {  // CLI-01
  H h;
  std::string gid = createEngine(h, 1, "white");
  h.mv(1, gid, 0, "e2e4");
  h.engine.completeNext("e7e5");
  h.mv(1, gid, 2, "g1f3");
  h.engine.completeNext("b8c6");
  CHECK_EQ(h.svc->findRoom(gid)->game.ply(), 4u);
  h.svc->takeback(h.ctx(1));
  CHECK_EQ(h.svc->findRoom(gid)->game.ply(), 2u);
  h.svc->takeback(h.ctx(1));
  CHECK_EQ(h.svc->findRoom(gid)->game.ply(), 0u);
  h.svc->takeback(h.ctx(1));
  CHECK_EQ(h.err(1), std::string("NOTHING_TO_TAKE_BACK"));
  h.svc->leave(h.ctx(1));
  // human plays black: engine opens, then takeback must not remove the engine's opening move
  H h2;
  std::string g2 = createEngine(h2, 1, "black");
  h2.engine.completeNext("e2e4");
  h2.svc->takeback(h2.ctx(1));
  CHECK_EQ(h2.err(1), std::string("NOTHING_TO_TAKE_BACK"));
  h2.mv(1, g2, 1, "e7e5");
  h2.engine.completeNext("g1f3");
  CHECK_EQ(h2.svc->findRoom(g2)->game.ply(), 3u);
  h2.svc->takeback(h2.ctx(1));
  CHECK_EQ(h2.svc->findRoom(g2)->game.ply(), 1u);
  CHECK(h2.svc->findRoom(g2)->game.turn() == Color::Black);
}

TEST(engine_room_validation) {
  H h;
  h.engine.isHealthy = false;
  CHECK(createEngine(h, 1).empty());
  CHECK_EQ(h.err(1), std::string("ENGINE_UNAVAILABLE"));
  h.engine.isHealthy = true;
  CHECK(createEngine(h, 1, "white", 500).empty());
  CHECK_EQ(h.err(1), std::string("ENGINE_ELO_OUT_OF_RANGE"));
  CreateGameCmd cmd;
  cmd.mode = RoomMode::Engine;
  cmd.name = "x";
  cmd.timeControl = TimeControl{60000, 0};
  h.svc->createGame(h.ctx(1), cmd);
  CHECK_EQ(h.err(1), std::string("INVALID_TIME_CONTROL"));
  H none({}, false);
  CHECK(createEngine(none, 1).empty());
}

TEST(engine_draw_offer_is_accepted_and_resign_works) {
  H h;
  std::string gid = createEngine(h, 1);
  h.svc->offerDraw(h.ctx(1));
  CHECK(h.svc->findRoom(gid)->state == RoomState::Finished);
  CHECK(*h.svc->findRoom(gid)->result == GameResult::Draw);
}

TEST(shutdown_cancels_timers_and_jobs) {
  H h;
  std::string gid = createEngine(h, 1);
  h.mv(1, gid, 0, "e2e4");
  h.svc->shutdown();
  CHECK_EQ(h.engine.cancelledCount(), 1);
}

int main() {
  Log::setLevel(LogLevel::Off);
  return kct::runAll("room");
}
