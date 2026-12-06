#include "application/protocol_json.hpp"

namespace kc::proto {

Json envelope(const std::string& type, const std::string& reqId, Json payload) {
  Json j = Json::object();
  j["v"] = kVersion;
  j["type"] = type;
  if (!reqId.empty()) j["id"] = reqId;
  j["payload"] = std::move(payload);
  return j;
}

Json errorMessage(const std::string& reqId, const Error& e) {
  Json p = Json::object();
  p["code"] = e.code;
  p["message"] = e.message;
  if (e.retryAfterMs > 0) p["retryAfterMs"] = e.retryAfterMs;
  return envelope("error", reqId, std::move(p));
}

Json clocksJson(const Room& r, int64_t nowMs, int64_t unixMs) {
  if (r.tc.untimed()) return Json();
  Json c = Json::object();
  c["whiteMs"] = r.clock.remaining(Color::White, nowMs);
  c["blackMs"] = r.clock.remaining(Color::Black, nowMs);
  c["running"] = r.clock.running() ? Json(colorName(r.clock.turn())) : Json();
  c["serverTimeMs"] = unixMs;
  return c;
}

static Json claimable(const Room& r) {
  Json c = Json::object();
  bool active = r.state == RoomState::Active;
  c["threefold"] = active && r.game.canClaimThreefold();
  c["fiftyMove"] = active && r.game.canClaimFiftyMove();
  return c;
}

Json snapshotJson(const Room& r, std::optional<Color> viewer, int64_t nowMs, int64_t unixMs) {
  Json p = Json::object();
  p["gameId"] = r.id;
  p["mode"] = r.mode == RoomMode::Online ? "online" : "engine";
  p["state"] = stateName(r.state);
  p["fen"] = r.game.position().toFen();
  p["turn"] = colorName(r.game.turn());
  p["status"] = statusName(r.game.status());
  p["ply"] = static_cast<int64_t>(r.game.ply());
  Json moves = Json::array();
  for (const auto& m : r.game.moves()) {
    Json mj = Json::object();
    mj["ply"] = m.ply;
    mj["uci"] = m.uci;
    mj["san"] = m.san;
    moves.push(std::move(mj));
  }
  p["moves"] = std::move(moves);
  Json players = Json::object();
  for (Color c : {Color::White, Color::Black}) {
    const auto& s = r.seat(c);
    if (!s) { players[colorName(c)] = Json(); continue; }
    Json sj = Json::object();
    sj["name"] = s->name;
    sj["connected"] = s->connected;
    sj["isEngine"] = s->isEngine;
    players[colorName(c)] = std::move(sj);
  }
  p["players"] = std::move(players);
  if (viewer && r.seat(*viewer)) {
    Json you = Json::object();
    you["color"] = colorName(*viewer);
    you["playerId"] = r.seat(*viewer)->playerId;
    p["you"] = std::move(you);
  } else {
    p["you"] = Json();
  }
  p["drawOffer"] = r.draw.pending() ? Json(colorName(*r.draw.pending())) : Json();
  p["rematchOffer"] = r.rematchOfferBy ? Json(colorName(*r.rematchOfferBy)) : Json();
  Json tc = Json::object();
  tc["baseMs"] = r.tc.baseMs;
  tc["incrementMs"] = r.tc.incrementMs;
  p["timeControl"] = std::move(tc);
  p["clocks"] = clocksJson(r, nowMs, unixMs);
  if (r.result) {
    Json res = Json::object();
    res["result"] = resultString(*r.result);
    res["reason"] = reasonName(*r.reason);
    p["result"] = std::move(res);
  } else {
    p["result"] = Json();
  }
  p["claimable"] = claimable(r);
  if (r.mode == RoomMode::Engine) {
    Json e = Json::object();
    e["color"] = colorName(r.engineColor());
    e["elo"] = r.engineElo ? Json(*r.engineElo) : Json();
    e["thinking"] = r.engineJob != 0;
    e["stalled"] = r.engineStalled;
    p["engine"] = std::move(e);
  } else {
    p["engine"] = Json();
  }
  return p;
}

Json moveAppliedJson(const Room& r, const MoveRecord& rec, const char* by, int64_t nowMs, int64_t unixMs) {
  Json p = Json::object();
  p["gameId"] = r.id;
  p["ply"] = rec.ply;
  p["uci"] = rec.uci;
  p["san"] = rec.san;
  p["by"] = by;
  p["fen"] = r.game.position().toFen();
  p["turn"] = colorName(r.game.turn());
  p["status"] = statusName(r.game.status());
  p["clocks"] = clocksJson(r, nowMs, unixMs);
  p["drawOffer"] = Json();
  p["claimable"] = claimable(r);
  return p;
}

Json finishedJson(const Room& r, int64_t nowMs, int64_t unixMs) {
  Json p = Json::object();
  p["gameId"] = r.id;
  p["result"] = r.result ? resultString(*r.result) : "";
  p["reason"] = r.reason ? reasonName(*r.reason) : "";
  p["clocks"] = clocksJson(r, nowMs, unixMs);
  return p;
}

}  // namespace kc::proto

namespace kc::proto {

static Json scoreJson(const std::optional<EngineScore>& s) {
  if (!s) return Json();
  Json j = Json::object();
  j["kind"] = s->kind == EngineScore::Kind::Mate ? "mate" : "cp";
  j["value"] = s->value;
  return j;
}

static Json lineJson(const EngineLine& l) {
  Json j = Json::object();
  j["rank"] = l.rank;
  j["depth"] = l.depth;
  j["score"] = scoreJson(l.score);
  j["nodes"] = l.nodes;
  Json pv = Json::array();
  for (const auto& m : l.pv) pv.push(m);
  j["pv"] = std::move(pv);
  return j;
}

Json analysisResultJson(const std::string& fen, const SearchResult& r) {
  Json j = Json::object();
  j["fen"] = fen;
  j["bestMove"] = r.bestMove ? Json(*r.bestMove) : Json();
  const EngineLine* top = r.lines.empty() ? nullptr : &r.lines.front();
  j["score"] = top ? scoreJson(top->score) : Json();
  j["depth"] = r.completedDepth;
  j["nodes"] = r.nodes;
  j["timeMs"] = r.timeMs;
  Json pv = Json::array();
  if (top) for (const auto& m : top->pv) pv.push(m);
  j["pv"] = std::move(pv);
  Json lines = Json::array();
  for (const auto& l : r.lines) lines.push(lineJson(l));
  j["lines"] = std::move(lines);
  j["truncated"] = r.truncated;
  j["fromCache"] = r.fromCache;
  j["engineVersion"] = r.engineVersion;
  return j;
}

}  // namespace kc::proto
