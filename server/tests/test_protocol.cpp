#include <fstream>
#include <sstream>

#include "application/analysis_service.hpp"
#include "application/protocol_handler.hpp"
#include "application/protocol_parser.hpp"
#include "fakes.hpp"
#include "kc_test.hpp"
#include "util/log.hpp"

using namespace kc;
using namespace kct;

static std::string fixturesDir() {
  const char* d = std::getenv("KC_FIXTURES");
  return d ? d : "../protocol/fixtures";
}

static Json loadFixture(const char* name) {
  std::ifstream f(fixturesDir() + "/" + name);
  std::stringstream ss;
  ss << f.rdbuf();
  auto j = Json::parse(ss.str(), 32);
  if (!j) { std::printf("cannot load fixture %s: %s\n", name, j.error().message.c_str()); return Json::array(); }
  return j.value();
}

// The message may be a JSON object, or a raw string for malformed-JSON cases.
static std::string wire(const Json& m) { return m.isString() ? m.str() : m.dump(); }

TEST(fixtures_valid_messages_parse) {
  Json v = loadFixture("valid.json");
  CHECK(v.items().size() >= 20);
  for (const auto& c : v.items()) {
    std::string text = wire(*c.find("message"));
    auto r = parseClientMessage(text);
    if (!r.ok()) std::printf("    valid fixture rejected: %s: %s\n", c.find("name")->str().c_str(), r.error().message.c_str());
    CHECK(r.ok());
  }
}

TEST(fixtures_invalid_messages_are_rejected_with_the_documented_code) {
  Json v = loadFixture("invalid.json");
  CHECK(v.items().size() >= 25);
  for (const auto& c : v.items()) {
    std::string text = wire(*c.find("message"));
    auto r = parseClientMessage(text);
    CHECK(!r.ok());
    if (!r.ok() && r.error().code != c.find("code")->str())
      std::printf("    %s: expected %s got %s\n", c.find("name")->str().c_str(), c.find("code")->str().c_str(), r.error().code.c_str());
    if (!r.ok()) CHECK_EQ(r.error().code, c.find("code")->str());
  }
}

TEST(parse_extracts_typed_fields) {
  auto r = parseClientMessage(R"({"v":1,"type":"game.create","id":"x","payload":{"name":"  Ann  ","timeControl":{"baseSeconds":300,"incrementSeconds":2}}})");
  CHECK(r.ok());
  auto& c = std::get<CreateGameCmd>(r.value().cmd);
  CHECK_EQ(c.name, std::string("Ann"));
  CHECK_EQ(c.timeControl.baseMs, 300000);
  CHECK_EQ(c.timeControl.incrementMs, 2000);
  auto m = parseClientMessage(R"({"v":1,"type":"game.move","payload":{"gameId":"g","expectedPly":3,"from":"a7","to":"a8","promotion":"q"}})");
  CHECK(m.ok());
  auto& mc = std::get<MoveCmd>(m.value().cmd);
  CHECK(mc.promotion == PieceType::Queen && mc.from == *parseSquare("a7"));
}

TEST(request_id_is_echoed_even_on_errors) {
  std::string id;
  auto r = parseClientMessage(R"({"v":1,"type":"game.nope","id":"abc"})", &id);
  CHECK(!r.ok());
  CHECK_EQ(id, std::string("abc"));
}

struct HH {
  FakeTime time;
  FakePublisher pub;
  SeqRandom rnd;
  FakeEngine engine;
  Metrics metrics;
  std::unique_ptr<RoomService> rooms;
  std::unique_ptr<AnalysisService> analysis;
  std::unique_ptr<ProtocolHandler> handler;

  HH(ProtocolLimits pl = {}, AnalysisLimits al = {}) {
    RoomServiceDeps d{time, time, pub, rnd, &engine, &metrics};
    rooms = std::make_unique<RoomService>(d, RoomLimits{});
    analysis = std::make_unique<AnalysisService>(time, engine, *rooms, pub, al, &metrics);
    handler = std::make_unique<ProtocolHandler>(time, pub, *rooms, analysis.get(), &engine, pl, &metrics);
  }
  void connect(ConnectionId c, const char* ip = "1.2.3.4") { handler->onConnected(c, ip); }
  void send(ConnectionId c, const std::string& text) { handler->onMessage(c, text); }
};

static const char* kStart = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";
static std::string analysisMsg(const std::string& fen, int depth = 10) {
  Json p = Json::object();
  p["fen"] = fen;
  p["depth"] = depth;
  Json m = Json::object();
  m["v"] = 1; m["type"] = "analysis.request"; m["id"] = "a"; m["payload"] = p;
  return m.dump();
}

TEST(handler_sends_session_ready_and_routes_a_game) {
  HH h;
  h.connect(1);
  h.connect(2);
  auto* ready = h.pub.payload(1, "session.ready");
  CHECK(ready && ready->find("protocol")->integer() == 1);
  CHECK(ready->find("engine")->find("available")->boolean());
  h.send(1, R"({"v":1,"type":"game.create","id":"c1","payload":{"name":"A"}})");
  auto* created = h.pub.last(1, "game.created");
  CHECK(created && created->find("id")->str() == "c1");
  std::string gid = created->find("payload")->find("gameId")->str();
  h.send(2, R"({"v":1,"type":"game.join","payload":{"gameId":")" + gid + R"(","name":"B"}})");
  h.send(1, R"({"v":1,"type":"game.move","payload":{"gameId":")" + gid + R"(","expectedPly":0,"from":"e2","to":"e4"}})");
  CHECK_EQ(h.pub.count(2, "game.move_applied"), 1);
}

TEST(handler_rate_limits_and_closes_abusive_connections) {  // SEC-08
  ProtocolLimits pl;
  pl.ratePerSec = 1;
  pl.burst = 3;
  pl.maxStrikes = 5;
  HH h(pl);
  h.connect(1);
  for (int i = 0; i < 3; ++i) h.send(1, R"({"v":1,"type":"ping"})");
  CHECK_EQ(h.pub.count(1, "pong"), 3);
  h.send(1, R"({"v":1,"type":"ping"})");
  CHECK_EQ(h.pub.lastErrorCode(1), std::string("RATE_LIMITED"));
  CHECK(h.pub.payload(1, "error")->find("retryAfterMs")->integer() > 0);
  CHECK(h.pub.closed.empty());
  for (int i = 0; i < 10; ++i) h.send(1, R"({"v":1,"type":"ping"})");
  CHECK(!h.pub.closed.empty());
  CHECK_EQ(h.pub.closed.back().second, 1008);
  h.time.advance(5000);
}

TEST(handler_rejects_garbage_and_oversize_without_crashing) {
  ProtocolLimits pl;
  pl.maxFrameBytes = 100;
  HH h(pl);
  h.connect(1);
  h.send(1, "{broken");
  CHECK_EQ(h.pub.lastErrorCode(1), std::string("INVALID_JSON"));
  h.send(1, std::string(500, 'x'));
  CHECK_EQ(h.pub.lastErrorCode(1), std::string("INVALID_MESSAGE"));
  h.send(1, R"({"v":1,"type":"game.move","payload":{"gameId":"g"}})");
  CHECK_EQ(h.pub.lastErrorCode(1), std::string("INVALID_PAYLOAD"));
  h.send(1, R"({"v":1,"type":"game.move","payload":{"gameId":"g","expectedPly":0,"from":"e2","to":"e4"}})");
  CHECK_EQ(h.pub.lastErrorCode(1), std::string("NOT_IN_GAME"));
  h.handler->onMessage(999, "{}");  // unknown connection: ignored
}

TEST(analysis_validates_and_normalises_fen) {
  HH h;
  h.connect(1);
  h.send(1, analysisMsg("not a fen"));
  CHECK_EQ(h.pub.lastErrorCode(1), std::string("INVALID_FEN"));
  h.send(1, analysisMsg("7k/5Q2/6K1/8/8/8/8/8 b - - 0 1"));  // stalemate
  CHECK_EQ(h.pub.lastErrorCode(1), std::string("TERMINAL_POSITION"));
  CHECK_EQ(h.engine.jobs.size(), 0u);
  // injection attempt: extra UCI commands after the FEN never reach the engine
  h.send(1, analysisMsg(std::string(kStart) + "\nquit"));
  CHECK_EQ(h.pub.lastErrorCode(1), std::string("INVALID_FEN"));
  h.send(1, analysisMsg("rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq e3 0 1"));
  CHECK_EQ(h.engine.jobs.size(), 1u);
  CHECK_EQ(h.engine.lastJob()->req.fen, std::string("rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq - 0 1"));
  CHECK(h.engine.lastJob()->req.purpose == SearchPurpose::Analysis);
  CHECK(h.engine.lastJob()->req.softDeadlineMs == 15000);
}

TEST(analysis_result_is_delivered_and_newest_request_cancels_older) {  // ENG-05
  HH h;
  h.connect(1);
  h.send(1, analysisMsg(kStart, 10));
  h.send(1, analysisMsg(kStart, 12));
  CHECK_EQ(h.engine.cancelledCount(), 1);
  h.engine.completeNext("e2e4");
  auto* res = h.pub.payload(1, "analysis.result");
  CHECK(res && res->find("bestMove")->str() == "e2e4");
  h.send(1, analysisMsg(kStart, 10));
  h.send(1, R"({"v":1,"type":"analysis.cancel","id":"x"})");
  CHECK_EQ(h.pub.count(1, "analysis.cancelled"), 1);
  CHECK_EQ(h.engine.cancelledCount(), 2);
}

TEST(analysis_cancelled_on_disconnect) {
  HH h;
  h.connect(1);
  h.send(1, analysisMsg(kStart));
  h.handler->onDisconnected(1);
  CHECK_EQ(h.engine.cancelledCount(), 1);
}

TEST(analysis_locked_during_live_online_game_but_not_engine_game) {  // SEC-10
  HH h;
  h.connect(1);
  h.connect(2);
  h.send(1, R"({"v":1,"type":"game.create","payload":{"name":"A"}})");
  std::string gid = h.pub.payload(1, "game.created")->find("gameId")->str();
  h.send(1, analysisMsg(kStart));
  CHECK_EQ(h.engine.jobs.size(), 1u);  // waiting room is not a live game
  h.send(2, R"({"v":1,"type":"game.join","payload":{"gameId":")" + gid + R"(","name":"B"}})");
  h.send(1, analysisMsg(kStart));
  CHECK_EQ(h.pub.lastErrorCode(1), std::string("ANALYSIS_LOCKED_IN_GAME"));
  h.send(2, analysisMsg(kStart));
  CHECK_EQ(h.pub.lastErrorCode(2), std::string("ANALYSIS_LOCKED_IN_GAME"));
  CHECK_EQ(h.engine.jobs.size(), 1u);
  h.send(1, R"({"v":1,"type":"game.resign"})");
  h.send(1, analysisMsg(kStart));
  CHECK_EQ(h.engine.jobs.size(), 2u);  // allowed again once the game is over
}

TEST(analysis_rate_limits_per_session_and_per_ip) {  // SEC-01
  AnalysisLimits al;
  al.perSessionPerMin = 3;
  al.perIpPerMin = 5;
  HH h({}, al);
  h.connect(1, "5.5.5.5");
  h.connect(2, "5.5.5.5");
  for (int i = 0; i < 3; ++i) h.send(1, analysisMsg(kStart, 5 + i));
  CHECK_EQ(h.engine.jobs.size(), 3u);
  h.send(1, analysisMsg(kStart, 9));
  CHECK_EQ(h.pub.lastErrorCode(1), std::string("RATE_LIMITED"));
  CHECK(h.pub.payload(1, "error")->find("retryAfterMs")->integer() > 0);
  h.send(2, analysisMsg(kStart, 6));
  h.send(2, analysisMsg(kStart, 7));
  CHECK_EQ(h.engine.jobs.size(), 5u);
  h.send(2, analysisMsg(kStart, 8));
  CHECK_EQ(h.pub.lastErrorCode(2), std::string("RATE_LIMITED"));  // the IP budget (5) is shared
  h.time.advance(61000);
  h.send(2, analysisMsg(kStart, 8));
  CHECK_EQ(h.engine.jobs.size(), 6u);
}

TEST(analysis_engine_errors_are_forwarded_with_retry_after) {
  HH h;
  h.connect(1);
  h.send(1, analysisMsg(kStart));
  h.engine.failNext(makeError("ENGINE_BUSY", "busy", 700));
  auto* p = h.pub.payload(1, "error");
  CHECK(p && p->find("code")->str() == "ENGINE_BUSY" && p->find("retryAfterMs")->integer() == 700);
}

TEST(detached_analysis_for_http_path) {
  HH h;
  std::optional<Result<Json>> out;
  AnalysisCmd cmd;
  cmd.fen = kStart;
  cmd.depth = 8;
  JobId id = h.analysis->requestDetached("9.9.9.9", cmd, [&](Result<Json> r) { out = std::move(r); });
  CHECK(id != 0);
  h.engine.completeNext("d2d4");
  CHECK(out && out->ok() && out->value().find("bestMove")->str() == "d2d4");
  std::optional<Result<Json>> bad;
  cmd.fen = "garbage";
  h.analysis->requestDetached("9.9.9.9", cmd, [&](Result<Json> r) { bad = std::move(r); });
  CHECK(bad && !bad->ok() && bad->error().code == "INVALID_FEN");
}

int main() {
  Log::setLevel(LogLevel::Off);
  return kct::runAll("protocol");
}
