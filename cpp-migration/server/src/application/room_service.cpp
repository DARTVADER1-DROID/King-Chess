#include "application/room_service.hpp"

#include <algorithm>

#include "application/protocol_json.hpp"
#include "util/crypto.hpp"
#include "util/log.hpp"

namespace kc {
namespace {
std::string hashToken(const std::string& token) {
  auto h = crypto::sha256(token);
  return crypto::hexEncode(std::string_view(reinterpret_cast<const char*>(h.data()), h.size()));
}
GameResult winFor(Color c) { return c == Color::White ? GameResult::WhiteWins : GameResult::BlackWins; }
}  // namespace

RoomService::RoomService(RoomServiceDeps deps, RoomLimits limits, EngineBudget budget)
    : d_(deps), limits_(limits), budget_(std::move(budget)) {}

// ---------- plumbing ----------

void RoomService::onConnected(ConnectionId conn, const std::string& ip) { connIp_[conn] = ip; }

void RoomService::fail(const Ctx& c, const Error& e) { d_.events.send(c.conn, proto::errorMessage(c.reqId, e)); }

void RoomService::reply(const Ctx& c, const char* type, Json payload) {
  d_.events.send(c.conn, proto::envelope(type, c.reqId, std::move(payload)));
}

void RoomService::sendTo(const Seat& s, Json message) {
  if (s.connected && s.conn != 0 && !s.isEngine) d_.events.send(s.conn, std::move(message));
}

void RoomService::broadcast(const Room& r, const char* type, Json payload) {
  for (Color c : {Color::White, Color::Black})
    if (r.seat(c)) sendTo(*r.seat(c), proto::envelope(type, "", payload));
}

void RoomService::broadcastExcept(const Room& r, Color skip, const char* type, Json payload) {
  Color other = opposite(skip);
  if (r.seat(other)) sendTo(*r.seat(other), proto::envelope(type, "", std::move(payload)));
}

Json RoomService::snapshotFor(const Room& r, std::optional<Color> viewer) const {
  return proto::snapshotJson(r, viewer, d_.clock.nowMs(), d_.clock.unixMs());
}

void RoomService::sendSnapshot(const Room& r, Color to, const char* type, const std::string& reqId) {
  if (!r.seat(to)) return;
  sendTo(*r.seat(to), proto::envelope(type, reqId, snapshotFor(r, to)));
}

Room* RoomService::roomOf(ConnectionId conn, Color* color) {
  auto it = bindings_.find(conn);
  if (it == bindings_.end()) return nullptr;
  auto r = rooms_.find(it->second.roomId);
  if (r == rooms_.end()) return nullptr;
  if (color) *color = it->second.color;
  return r->second.get();
}

const Room* RoomService::findRoom(const std::string& id) const {
  auto it = rooms_.find(id);
  return it == rooms_.end() ? nullptr : it->second.get();
}

size_t RoomService::roomCount(RoomState s) const {
  size_t n = 0;
  for (auto& [id, r] : rooms_) if (r->state == s) ++n;
  return n;
}

bool RoomService::engineAccessAllowed(ConnectionId conn) const {
  auto it = bindings_.find(conn);
  if (it == bindings_.end()) return true;
  auto r = rooms_.find(it->second.roomId);
  if (r == rooms_.end()) return true;
  return !(r->second->mode == RoomMode::Online && r->second->state == RoomState::Active);  // SEC-10
}

std::unique_ptr<Seat> RoomService::makeSeat(const std::string& name, Color color, std::string& tokenOut) {
  auto s = std::make_unique<Seat>();
  s->playerId = d_.random.newId();
  s->name = name;
  s->color = color;
  tokenOut = d_.random.newToken();
  s->tokenHash = hashToken(tokenOut);
  return s;
}

Room* RoomService::newRoom(RoomMode mode, const TimeControl& tc, const std::string& ip) {
  auto r = std::make_unique<Room>();
  r->id = d_.random.newId();
  r->mode = mode;
  r->tc = tc;
  r->clock = GameClock(tc);
  r->draw = DrawNegotiation(limits_.drawCooldownMs, limits_.maxDrawOffers);
  r->createdMs = d_.clock.nowMs();
  r->ownerIp = ip;
  Room* raw = r.get();
  rooms_[raw->id] = std::move(r);
  ++openByIp_[ip];
  if (d_.metrics) d_.metrics->inc("kc_games_created_total");
  return raw;
}

void RoomService::bind(ConnectionId conn, const std::string& roomId, Color color) { bindings_[conn] = Binding{roomId, color}; }
void RoomService::unbind(ConnectionId conn) { bindings_.erase(conn); }

void RoomService::closeAccounting(Room& r) {
  auto it = openByIp_.find(r.ownerIp);
  if (it != openByIp_.end() && --it->second <= 0) openByIp_.erase(it);
}

void RoomService::eraseRoom(const std::string& id) {
  auto it = rooms_.find(id);
  if (it == rooms_.end()) return;
  Room& r = *it->second;
  if (r.state == RoomState::Waiting || r.state == RoomState::Active) closeAccounting(r);
  if (r.flagTimer) d_.timers.cancelTimer(r.flagTimer);
  if (r.engineRetryTimer) d_.timers.cancelTimer(r.engineRetryTimer);
  cancelEngine(r);
  for (Color c : {Color::White, Color::Black}) {
    if (!r.seat(c)) continue;
    if (r.seat(c)->graceTimer) d_.timers.cancelTimer(r.seat(c)->graceTimer);
    if (r.seat(c)->conn) {
      auto b = bindings_.find(r.seat(c)->conn);
      if (b != bindings_.end() && b->second.roomId == id) bindings_.erase(b);
    }
  }
  rooms_.erase(it);
}

// ---------- create / join / resume ----------

void RoomService::createGame(const Ctx& c, const CreateGameCmd& cmd) {
  if (bindings_.count(c.conn)) return fail(c, makeError("ALREADY_IN_GAME", "leave your current game first"));
  if (static_cast<int>(rooms_.size()) >= limits_.maxRooms) return fail(c, makeError("SERVER_FULL", "the server is at capacity", 5000));
  std::string ip = connIp_.count(c.conn) ? connIp_[c.conn] : "";
  if (openByIp_[ip] >= limits_.maxOpenRoomsPerIp) return fail(c, makeError("TOO_MANY_ROOMS", "too many open games from this address"));

  if (cmd.mode == RoomMode::Engine) {
    if (!d_.engine || !d_.engine->healthy()) return fail(c, makeError("ENGINE_UNAVAILABLE", "the engine is not available", 2000));
    if (!cmd.timeControl.untimed()) return fail(c, makeError("INVALID_TIME_CONTROL", "engine games are untimed"));
    if (cmd.elo) {
      auto caps = d_.engine->capabilities();
      if (!caps.eloSupported) return fail(c, makeError("ENGINE_ELO_UNSUPPORTED", "this engine cannot limit its strength"));
      if (*cmd.elo < caps.eloMin || *cmd.elo > caps.eloMax)
        return fail(c, makeError("ENGINE_ELO_OUT_OF_RANGE", "elo must be between " + std::to_string(caps.eloMin) + " and " + std::to_string(caps.eloMax)));
    }
  }

  Color mine = Color::White;
  if (cmd.colorPref == "black") mine = Color::Black;
  else if (cmd.colorPref == "random") mine = d_.random.coinFlip() ? Color::White : Color::Black;

  Room* r = newRoom(cmd.mode, cmd.timeControl, ip);
  std::string token;
  auto seat = makeSeat(cmd.name, mine, token);
  seat->conn = c.conn;
  seat->connected = true;
  r->seat(mine) = *seat;
  bind(c.conn, r->id, mine);

  if (cmd.mode == RoomMode::Engine) {
    Seat e;
    e.playerId = d_.random.newId();
    e.name = "Stockfish";
    e.color = opposite(mine);
    e.isEngine = true;
    e.connected = true;
    r->seat(opposite(mine)) = e;
    r->engineElo = cmd.elo;
    startPlay(*r);
  }

  Json p = Json::object();
  p["gameId"] = r->id;
  p["seatToken"] = token;
  p["snapshot"] = snapshotFor(*r, mine);
  reply(c, "game.created", std::move(p));
  if (r->mode == RoomMode::Engine) scheduleEngineMove(*r);
}

void RoomService::joinGame(const Ctx& c, const JoinGameCmd& cmd) {
  if (bindings_.count(c.conn)) return fail(c, makeError("ALREADY_IN_GAME", "leave your current game first"));
  auto it = rooms_.find(cmd.gameId);
  if (it == rooms_.end() || it->second->mode != RoomMode::Online) return fail(c, makeError("GAME_NOT_FOUND", "no game with that id"));
  Room& r = *it->second;
  if (r.state == RoomState::Active) return fail(c, makeError("GAME_FULL", "this game already has two players"));
  if (r.state != RoomState::Waiting) return fail(c, makeError("GAME_NOT_WAITING", "this game is no longer open"));  // GAME-02

  Color creator = r.seat(Color::White) ? Color::White : Color::Black;
  Color mine = opposite(creator);
  std::string token;
  auto seat = makeSeat(cmd.name, mine, token);
  seat->conn = c.conn;
  seat->connected = true;
  r.seat(mine) = *seat;
  bind(c.conn, r.id, mine);
  startPlay(r);

  Json p = Json::object();
  p["gameId"] = r.id;
  p["seatToken"] = token;
  p["snapshot"] = snapshotFor(r, mine);
  reply(c, "game.joined", std::move(p));
  sendSnapshot(r, creator, "game.snapshot", "");
}

void RoomService::startPlay(Room& r) {
  r.state = RoomState::Active;
  r.clock.start(Color::White, d_.clock.nowMs());
  armFlagTimer(r);
}

void RoomService::resumeGame(const Ctx& c, const ResumeCmd& cmd) {
  auto it = rooms_.find(cmd.gameId);
  if (it == rooms_.end()) return fail(c, makeError("GAME_NOT_FOUND", "no game with that id"));
  Room& r = *it->second;
  std::string h = hashToken(cmd.seatToken);
  std::optional<Color> color;
  for (Color col : {Color::White, Color::Black}) {
    const auto& s = r.seat(col);
    if (s && !s->isEngine && crypto::constantTimeEquals(s->tokenHash, h)) color = col;
  }
  if (!color) return fail(c, makeError("SEAT_TOKEN_INVALID", "that seat token does not belong to this game"));

  auto bound = bindings_.find(c.conn);
  if (bound != bindings_.end() && !(bound->second.roomId == r.id && bound->second.color == *color))
    return fail(c, makeError("ALREADY_IN_GAME", "leave your current game first"));

  Seat& seat = *r.seat(*color);
  if (seat.connected && seat.conn != 0 && seat.conn != c.conn) {  // take over from the old connection
    ConnectionId old = seat.conn;
    unbind(old);
    d_.events.send(old, proto::envelope("game.taken_over", "", Json::object()));
  }
  if (seat.graceTimer) { d_.timers.cancelTimer(seat.graceTimer); seat.graceTimer = 0; }
  seat.conn = c.conn;
  seat.connected = true;
  seat.detached = false;
  bind(c.conn, r.id, *color);
  sendSnapshot(r, *color, "game.snapshot", c.reqId);

  Json st = Json::object();
  st["gameId"] = r.id;
  st["color"] = colorName(*color);
  st["status"] = "connected";
  broadcastExcept(r, *color, "game.opponent_status", std::move(st));
  if (r.mode == RoomMode::Engine && r.state == RoomState::Active) scheduleEngineMove(r);
}

// ---------- disconnect / grace / leave ----------

void RoomService::onDisconnected(ConnectionId conn) {
  connIp_.erase(conn);
  Color color;
  Room* r = roomOf(conn, &color);
  if (!r) { bindings_.erase(conn); return; }
  unbind(conn);
  Seat& seat = *r->seat(color);
  seat.connected = false;
  seat.conn = 0;
  if (r->state == RoomState::Finished) {
    Json st = Json::object();
    st["gameId"] = r->id;
    st["color"] = colorName(color);
    st["status"] = "disconnected";
    broadcastExcept(*r, color, "game.opponent_status", std::move(st));
    return;
  }
  if (r->mode == RoomMode::Engine) cancelEngine(*r);
  Json st = Json::object();
  st["gameId"] = r->id;
  st["color"] = colorName(color);
  st["status"] = "disconnected";
  st["graceMs"] = limits_.graceMs;
  broadcastExcept(*r, color, "game.opponent_status", std::move(st));
  armGrace(*r, color);
}

void RoomService::armGrace(Room& r, Color c) {
  Seat& s = *r.seat(c);
  if (s.graceTimer) d_.timers.cancelTimer(s.graceTimer);
  std::string id = r.id;
  s.graceTimer = d_.timers.setTimer(limits_.graceMs, [this, id, c] { onGraceExpired(id, c); });
}

void RoomService::onGraceExpired(const std::string& roomId, Color c) {
  auto it = rooms_.find(roomId);
  if (it == rooms_.end()) return;
  Room& r = *it->second;
  Seat* s = r.seat(c) ? &*r.seat(c) : nullptr;
  if (!s) return;
  s->graceTimer = 0;
  if (s->connected) return;
  if (r.state == RoomState::Waiting) return abortRoom(roomId, "creator_left");
  if (r.state != RoomState::Active) return;
  if (r.mode == RoomMode::Engine) return abortRoom(roomId, "player_left");
  const auto& opp = r.seat(opposite(c));
  if (r.game.ply() == 0 || !opp || !opp->connected) return abortRoom(roomId, "abandoned");
  finishRoom(r, FinishReason::Abandonment, winFor(opposite(c)));  // GAME-01
}

void RoomService::abortRoom(const std::string& roomId, const char* reason) {
  auto it = rooms_.find(roomId);
  if (it == rooms_.end()) return;
  Room& r = *it->second;
  r.state = RoomState::Aborted;
  Json p = Json::object();
  p["gameId"] = r.id;
  p["reason"] = reason;
  broadcast(r, "game.aborted", std::move(p));
  if (d_.metrics) d_.metrics->inc(std::string("kc_games_aborted_total{reason=\"") + reason + "\"}");
  closeAccounting(r);
  eraseRoom(roomId);
}

void RoomService::leave(const Ctx& c) {
  Color color;
  Room* r = roomOf(c.conn, &color);
  if (!r) return fail(c, makeError("NOT_IN_GAME", "you are not in a game"));
  std::string id = r->id;
  Seat& seat = *r->seat(color);
  seat.detached = true;
  switch (r->state) {
    case RoomState::Waiting: {
      unbind(c.conn);
      seat.conn = 0;
      abortRoom(id, "creator_left");
      Json p = Json::object();
      d_.events.send(c.conn, proto::envelope("game.left", c.reqId, std::move(p)));
      return;
    }
    case RoomState::Active: {
      if (r->mode == RoomMode::Engine) {
        unbind(c.conn);
        seat.conn = 0;
        d_.events.send(c.conn, proto::envelope("game.left", c.reqId, Json::object()));
        abortRoom(id, "player_left");
        return;
      }
      finishRoom(*r, FinishReason::Resignation, winFor(opposite(color)));  // leaving a live game counts as resigning
      break;
    }
    default: break;
  }
  // detach only: the opponent keeps the board and the result (GAME-03)
  r = rooms_.count(id) ? rooms_[id].get() : nullptr;
  if (!r) return;
  unbind(c.conn);
  Seat& s2 = *r->seat(color);
  s2.conn = 0;
  s2.connected = false;
  Json st = Json::object();
  st["gameId"] = id;
  st["color"] = colorName(color);
  st["status"] = "left";
  broadcastExcept(*r, color, "game.opponent_status", std::move(st));
  d_.events.send(c.conn, proto::envelope("game.left", c.reqId, Json::object()));
  bool allGone = true;
  for (Color col : {Color::White, Color::Black})
    if (r->seat(col) && !r->seat(col)->isEngine && !r->seat(col)->detached) allGone = false;
  if (allGone) eraseRoom(id);
}

// ---------- moves ----------

void RoomService::move(const Ctx& c, const MoveCmd& cmd) {
  Color color;
  Room* r = roomOf(c.conn, &color);
  if (!r || r->id != cmd.gameId) return fail(c, makeError("NOT_IN_GAME", "you are not in that game"));
  if (r->state == RoomState::Waiting) return fail(c, makeError("GAME_NOT_ACTIVE", "waiting for an opponent"));
  if (r->state != RoomState::Active) return fail(c, makeError("GAME_FINISHED", "the game is over"));
  int64_t now = d_.clock.nowMs();
  if (auto flagged = r->clock.flagged(now)) {
    finishRoom(*r, FinishReason::Timeout, winFor(opposite(*flagged)));
    return fail(c, makeError("GAME_FINISHED", "time has run out"));
  }
  if (r->game.turn() != color) return fail(c, makeError("NOT_YOUR_TURN", "it is not your turn"));
  if (cmd.expectedPly != static_cast<int>(r->game.ply())) {
    fail(c, makeError("STALE_PLY", "your view of the game is out of date"));
    sendSnapshot(*r, color, "game.snapshot", "");
    return;
  }
  auto rec = applyMove(*r, color, Move{cmd.from, cmd.to, cmd.promotion}, "player");
  if (!rec) return fail(c, rec.error());
  Json ack = Json::object();
  ack["gameId"] = r->id;
  ack["ply"] = rec.value().ply;
  reply(c, "ack", std::move(ack));
  if (r->mode == RoomMode::Engine && r->state == RoomState::Active) scheduleEngineMove(*r);
}

Result<MoveRecord> RoomService::applyMove(Room& r, Color mover, Move m, const char* by) {
  auto rec = r.game.apply(m);
  if (!rec) return rec;
  int64_t now = d_.clock.nowMs();
  r.clock.onMove(mover, now);
  r.draw.clear();
  r.rematchOfferBy.reset();
  if (d_.metrics) d_.metrics->inc("kc_moves_total");
  broadcast(r, "game.move_applied", proto::moveAppliedJson(r, rec.value(), by, now, d_.clock.unixMs()));
  switch (r.game.status()) {
    case GameStatus::Checkmate: finishRoom(r, FinishReason::Checkmate, winFor(mover)); break;
    case GameStatus::Stalemate: finishRoom(r, FinishReason::Stalemate, GameResult::Draw); break;
    case GameStatus::Insufficient: finishRoom(r, FinishReason::Insufficient, GameResult::Draw); break;
    case GameStatus::Fivefold: finishRoom(r, FinishReason::Fivefold, GameResult::Draw); break;
    case GameStatus::SeventyFive: finishRoom(r, FinishReason::SeventyFive, GameResult::Draw); break;
    default: armFlagTimer(r); break;
  }
  return rec;
}

void RoomService::finishRoom(Room& r, FinishReason reason, GameResult result) {
  if (r.state == RoomState::Finished || r.state == RoomState::Aborted) return;
  int64_t now = d_.clock.nowMs();
  r.clock.stop(now);
  r.state = RoomState::Finished;
  r.result = result;
  r.reason = reason;
  r.finishedMs = now;
  r.draw.clear();
  if (r.flagTimer) { d_.timers.cancelTimer(r.flagTimer); r.flagTimer = 0; }
  if (r.engineRetryTimer) { d_.timers.cancelTimer(r.engineRetryTimer); r.engineRetryTimer = 0; }
  cancelEngine(r);
  for (Color c : {Color::White, Color::Black})
    if (r.seat(c) && r.seat(c)->graceTimer) { d_.timers.cancelTimer(r.seat(c)->graceTimer); r.seat(c)->graceTimer = 0; }
  closeAccounting(r);
  if (d_.metrics) d_.metrics->inc(std::string("kc_games_finished_total{reason=\"") + reasonName(reason) + "\"}");
  broadcast(r, "game.finished", proto::finishedJson(r, now, d_.clock.unixMs()));
}

// ---------- clocks ----------

void RoomService::armFlagTimer(Room& r) {
  if (r.flagTimer) { d_.timers.cancelTimer(r.flagTimer); r.flagTimer = 0; }
  if (r.tc.untimed() || r.state != RoomState::Active || !r.clock.running()) return;
  int64_t remaining = r.clock.remaining(r.clock.turn(), d_.clock.nowMs());
  std::string id = r.id;
  r.flagTimer = d_.timers.setTimer(std::max<int64_t>(1, remaining), [this, id] { onFlagTimer(id); });
}

void RoomService::onFlagTimer(const std::string& roomId) {
  auto it = rooms_.find(roomId);
  if (it == rooms_.end()) return;
  Room& r = *it->second;
  r.flagTimer = 0;
  if (r.state != RoomState::Active) return;
  if (auto f = r.clock.flagged(d_.clock.nowMs())) finishRoom(r, FinishReason::Timeout, winFor(opposite(*f)));  // GAME-06
  else armFlagTimer(r);
}

// ---------- resign / draw / claim ----------

void RoomService::resign(const Ctx& c) {
  Color color;
  Room* r = roomOf(c.conn, &color);
  if (!r) return fail(c, makeError("NOT_IN_GAME", "you are not in a game"));
  if (r->state != RoomState::Active) return fail(c, makeError("GAME_NOT_ACTIVE", "there is no game in progress"));  // GAME-02
  finishRoom(*r, FinishReason::Resignation, winFor(opposite(color)));
}

void RoomService::offerDraw(const Ctx& c) {
  Color color;
  Room* r = roomOf(c.conn, &color);
  if (!r) return fail(c, makeError("NOT_IN_GAME", "you are not in a game"));
  if (r->state != RoomState::Active) return fail(c, makeError("GAME_NOT_ACTIVE", "there is no game in progress"));
  if (r->mode == RoomMode::Engine) return finishRoom(*r, FinishReason::Agreement, GameResult::Draw);  // parity with the old AI mode
  auto st = r->draw.offer(color, d_.clock.nowMs());
  if (!st) return fail(c, st.error());
  Json p = Json::object();
  p["gameId"] = r->id;
  p["offeredBy"] = colorName(color);
  broadcast(*r, "game.draw_state", std::move(p));
}

void RoomService::respondDraw(const Ctx& c, bool accept) {
  Color color;
  Room* r = roomOf(c.conn, &color);
  if (!r) return fail(c, makeError("NOT_IN_GAME", "you are not in a game"));
  if (r->state != RoomState::Active) return fail(c, makeError("GAME_NOT_ACTIVE", "there is no game in progress"));
  auto res = r->draw.respond(color, accept, d_.clock.nowMs());
  if (!res) return fail(c, res.error());
  if (res.value()) return finishRoom(*r, FinishReason::Agreement, GameResult::Draw);
  Json p = Json::object();
  p["gameId"] = r->id;
  p["offeredBy"] = Json();
  p["declinedBy"] = colorName(color);
  broadcast(*r, "game.draw_state", std::move(p));
}

void RoomService::claimDraw(const Ctx& c) {
  Color color;
  Room* r = roomOf(c.conn, &color);
  if (!r) return fail(c, makeError("NOT_IN_GAME", "you are not in a game"));
  if (r->state != RoomState::Active) return fail(c, makeError("GAME_NOT_ACTIVE", "there is no game in progress"));
  if (!r->game.canClaimThreefold() && !r->game.canClaimFiftyMove()) return fail(c, makeError("NOT_CLAIMABLE", "no draw can be claimed in this position"));
  finishRoom(*r, FinishReason::Claim, GameResult::Draw);  // GAME-07
}

// ---------- rematch ----------

void RoomService::offerRematch(const Ctx& c) {
  Color color;
  Room* r = roomOf(c.conn, &color);
  if (!r || r->state != RoomState::Finished || r->mode != RoomMode::Online) return fail(c, makeError("REMATCH_UNAVAILABLE", "a rematch is only possible after a finished online game"));
  const auto& opp = r->seat(opposite(color));
  if (!opp || !opp->connected || opp->detached) return fail(c, makeError("REMATCH_UNAVAILABLE", "your opponent is not here"));
  if (r->rematchOfferBy) return fail(c, makeError("REMATCH_PENDING", "a rematch offer is already pending"));
  r->rematchOfferBy = color;
  Json p = Json::object();
  p["gameId"] = r->id;
  p["offeredBy"] = colorName(color);
  broadcast(*r, "game.rematch_state", std::move(p));
}

void RoomService::respondRematch(const Ctx& c, bool accept) {
  Color color;
  Room* r = roomOf(c.conn, &color);
  if (!r || r->state != RoomState::Finished || !r->rematchOfferBy || *r->rematchOfferBy == color)
    return fail(c, makeError("NO_REMATCH_OFFER", "there is no rematch offer to answer"));
  if (!accept) {
    r->rematchOfferBy.reset();
    Json p = Json::object();
    p["gameId"] = r->id;
    p["offeredBy"] = Json();
    p["declinedBy"] = colorName(color);
    broadcast(*r, "game.rematch_state", std::move(p));
    return;
  }
  Seat white = *r->seat(Color::White), black = *r->seat(Color::Black);
  if (!white.connected || !black.connected) return fail(c, makeError("REMATCH_UNAVAILABLE", "your opponent is not here"));
  std::string oldId = r->id;
  TimeControl tc = r->tc;
  std::string ip = r->ownerIp;

  Room* n = newRoom(RoomMode::Online, tc, ip);
  // colors swap: the old white player now has black
  Seat prevWhite = white, prevBlack = black;
  std::string tokW, tokB;
  auto nb = makeSeat(prevWhite.name, Color::Black, tokB);  // old white -> black
  auto nw = makeSeat(prevBlack.name, Color::White, tokW);  // old black -> white
  nb->conn = prevWhite.conn; nb->connected = true;
  nw->conn = prevBlack.conn; nw->connected = true;
  n->seat(Color::Black) = *nb;
  n->seat(Color::White) = *nw;
  // detach connections from the old room, bind to the new one
  unbind(prevWhite.conn);
  unbind(prevBlack.conn);
  bind(nb->conn, n->id, Color::Black);
  bind(nw->conn, n->id, Color::White);
  eraseRoom(oldId);
  startPlay(*n);
  if (d_.metrics) d_.metrics->inc("kc_rematches_total");

  auto sendStarted = [&](const Seat& s, const std::string& tok) {
    Json p = Json::object();
    p["gameId"] = n->id;
    p["seatToken"] = tok;
    p["snapshot"] = snapshotFor(*n, s.color);
    d_.events.send(s.conn, proto::envelope("game.rematch_started", "", std::move(p)));
  };
  sendStarted(*n->seat(Color::White), tokW);
  sendStarted(*n->seat(Color::Black), tokB);
}

// ---------- engine rooms ----------

void RoomService::cancelEngine(Room& r) {
  if (r.engineJob && d_.engine) d_.engine->cancel(r.engineJob);
  r.engineJob = 0;
  ++r.engineGen;
}

void RoomService::scheduleEngineMove(Room& r) {
  if (r.mode != RoomMode::Engine || r.state != RoomState::Active || r.engineJob != 0) return;
  Color ec = r.engineColor();
  if (r.game.turn() != ec) return;
  const auto& human = r.seat(opposite(ec));
  if (!human || !human->connected) return;  // resumes when the player comes back
  if (!d_.engine) return;
  r.engineStalled = false;
  uint64_t gen = ++r.engineGen;
  SearchRequest req;
  req.fen = r.game.position().toFen();
  req.purpose = SearchPurpose::Move;
  req.limits.movetimeMs = budget_.movetimeFor(r.engineElo);
  req.softDeadlineMs = req.limits.movetimeMs + budget_.softMarginMs;
  req.multiPv = 1;
  req.elo = r.engineElo;
  req.ownerKey = "room:" + r.id;
  req.gameKey = r.id;
  Json p = Json::object();
  p["gameId"] = r.id;
  broadcast(r, "engine.thinking", std::move(p));
  std::string id = r.id;
  r.engineJob = d_.engine->submit(std::move(req), [this, id, gen](Result<SearchResult> res) { onEngineResult(id, gen, std::move(res)); });
}

void RoomService::onEngineResult(const std::string& roomId, uint64_t gen, Result<SearchResult> res) {
  auto it = rooms_.find(roomId);
  if (it == rooms_.end()) return;
  Room& r = *it->second;
  if (gen != r.engineGen || r.state != RoomState::Active) return;
  r.engineJob = 0;
  Color ec = r.engineColor();

  auto stall = [&](const Error& e) {
    Json p = Json::object();
    p["gameId"] = r.id;
    p["code"] = e.code;
    p["message"] = e.message;
    if (e.retryAfterMs > 0) p["retryAfterMs"] = e.retryAfterMs;
    broadcast(r, "engine.error", std::move(p));
    r.engineStalled = true;
  };

  if (!res) {
    const Error& e = res.error();
    if (e.code == "ENGINE_BUSY" && r.engineRetries < limits_.engineRetries) {  // transparent retry with backoff
      ++r.engineRetries;
      int delay = e.retryAfterMs > 0 ? e.retryAfterMs : 500;
      std::string id = r.id;
      if (r.engineRetryTimer) d_.timers.cancelTimer(r.engineRetryTimer);
      r.engineRetryTimer = d_.timers.setTimer(delay, [this, id] {
        auto f = rooms_.find(id);
        if (f == rooms_.end()) return;
        f->second->engineRetryTimer = 0;
        scheduleEngineMove(*f->second);
      });
      return;
    }
    return stall(e);
  }
  r.engineRetries = 0;
  const SearchResult& sr = res.value();
  if (!sr.bestMove) return stall(makeError("ENGINE_NO_MOVE", "the engine returned no move"));
  auto mv = Move::parseUci(*sr.bestMove);
  if (!mv) return stall(makeError("ENGINE_BAD_MOVE", "the engine returned an unreadable move"));
  auto rec = applyMove(r, ec, *mv, "engine");
  if (!rec) stall(makeError("ENGINE_BAD_MOVE", "the engine returned an illegal move"));
}

void RoomService::engineRetry(const Ctx& c) {
  Color color;
  Room* r = roomOf(c.conn, &color);
  if (!r || r->mode != RoomMode::Engine || r->state != RoomState::Active) return fail(c, makeError("NOT_IN_GAME", "no engine game in progress"));
  r->engineRetries = 0;
  scheduleEngineMove(*r);
}

void RoomService::takeback(const Ctx& c) {
  Color color;
  Room* r = roomOf(c.conn, &color);
  if (!r || r->mode != RoomMode::Engine || r->state != RoomState::Active) return fail(c, makeError("TAKEBACK_UNAVAILABLE", "takeback is only available in engine games"));
  size_t ply = r->game.ply();
  size_t target;
  if (r->game.turn() == color) {
    if (ply < 2 || (color == Color::Black && ply < 3)) return fail(c, makeError("NOTHING_TO_TAKE_BACK", "there is no move of yours to take back"));
    target = ply - 2;
  } else {
    if (ply < 1) return fail(c, makeError("NOTHING_TO_TAKE_BACK", "there is no move of yours to take back"));
    target = ply - 1;
  }
  cancelEngine(*r);
  r->engineStalled = false;
  r->game.rewindTo(target);
  r->draw.clear();
  sendSnapshot(*r, color, "game.snapshot", c.reqId);
}

// ---------- housekeeping ----------

void RoomService::sweep() {
  int64_t now = d_.clock.nowMs();
  std::vector<std::string> toAbort, toErase;
  for (auto& [id, r] : rooms_) {
    if (r->state == RoomState::Waiting && now - r->createdMs > limits_.waitingTtlMs) toAbort.push_back(id);
    else if (r->state == RoomState::Finished && now - r->finishedMs > limits_.finishedTtlMs) toErase.push_back(id);
  }
  for (auto& id : toAbort) abortRoom(id, "waiting_timeout");
  for (auto& id : toErase) eraseRoom(id);
  if (d_.metrics) {
    d_.metrics->set("kc_rooms{state=\"waiting\"}", static_cast<double>(roomCount(RoomState::Waiting)));
    d_.metrics->set("kc_rooms{state=\"active\"}", static_cast<double>(roomCount(RoomState::Active)));
    d_.metrics->set("kc_rooms{state=\"finished\"}", static_cast<double>(roomCount(RoomState::Finished)));
  }
}

void RoomService::shutdown() {
  for (auto& [id, r] : rooms_) {
    if (r->flagTimer) { d_.timers.cancelTimer(r->flagTimer); r->flagTimer = 0; }
    if (r->engineRetryTimer) { d_.timers.cancelTimer(r->engineRetryTimer); r->engineRetryTimer = 0; }
    cancelEngine(*r);
    for (Color c : {Color::White, Color::Black})
      if (r->seat(c) && r->seat(c)->graceTimer) { d_.timers.cancelTimer(r->seat(c)->graceTimer); r->seat(c)->graceTimer = 0; }
  }
}

}  // namespace kc
