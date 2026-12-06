#include <cstdlib>
#include <fstream>
#include <sstream>

#include "domain/position.hpp"
#include "infrastructure/engine_pool.hpp"
#include "infrastructure/epoll_loop.hpp"
#include "infrastructure/uci_parser.hpp"
#include "kc_test.hpp"
#include "util/log.hpp"

using namespace kc;

static std::string enginePath() {
  const char* p = std::getenv("KC_FAKE_ENGINE");
  return p ? p : "build/fake_uci_engine";
}

static const char* kStart = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";

struct Env {
  EpollLoop loop;
  Metrics metrics;
  std::unique_ptr<EnginePool> pool;

  explicit Env(const char* mode, int poolSize = 1, int queueMax = 64, int stopGraceMs = 300) {
    setenv("KC_FAKE_MODE", mode, 1);
    EnginePoolOptions o;
    o.session.path = enginePath();
    o.session.stopGraceMs = stopGraceMs;
    o.session.startupTimeoutMs = 600;
    o.poolSize = poolSize;
    o.queueMax = queueMax;
    o.moveWaitMs = 1500;
    o.analysisWaitMs = 400;
    o.ownerMaxJobs = 2;
    pool = std::make_unique<EnginePool>(loop, o, &metrics);
    pool->start();
  }
  ~Env() { pool->shutdown(); unsetenv("KC_FAKE_MODE"); }

  bool waitUntil(const std::function<bool()>& pred, int maxMs = 4000) {
    int64_t end = loop.nowMs() + maxMs;
    while (!pred() && loop.nowMs() < end) loop.runFor(20);
    return pred();
  }
  bool ready() { return waitUntil([&] { return pool->healthy(); }); }
};

static SearchRequest req(SearchPurpose p, int depth, int movetime, const std::string& owner = "o", const std::string& fen = kStart) {
  SearchRequest r;
  r.fen = fen;
  r.purpose = p;
  r.limits.depth = depth;
  r.limits.movetimeMs = movetime;
  r.ownerKey = owner;
  return r;
}

TEST(parser_info_variants) {
  auto i = parseUciInfo("info depth 12 seldepth 18 multipv 2 score cp -34 nodes 1000 nps 5 time 40 pv e2e4 e7e5 g1f3");
  CHECK(i.has_value());
  CHECK_EQ(*i->depth, 12);
  CHECK_EQ(i->multipv, 2);
  CHECK(i->score && i->score->value == -34);
  CHECK_EQ(i->pv.size(), 3u);
  auto m = parseUciInfo("info depth 20 score mate -3 pv e1e2");
  CHECK(m && m->score->kind == EngineScore::Kind::Mate && m->score->value == -3);
  auto b = parseUciInfo("info depth 9 score cp 50 lowerbound pv e2e4");
  CHECK(b && b->scoreIsBound);
  CHECK(!parseUciInfo("info string NNUE evaluation using nn-xyz.nnue").has_value());
  CHECK(!parseUciInfo("info depth x score cp y").has_value());
  CHECK(!parseUciInfo("garbage").has_value());
  CHECK(!parseUciInfo("info depth 3 score cp").has_value());
  CHECK(parseBestmove("bestmove e2e4 ponder e7e5").value() == "e2e4");
  CHECK(parseBestmove("bestmove (none)").value().empty());
  CHECK(!parseBestmove("info depth 1").has_value());
  auto o = parseUciOption("option name UCI_Elo type spin default 3190 min 1320 max 3190");
  CHECK(o && o->name == "UCI_Elo" && *o->min == 1320 && *o->max == 3190);
  auto o2 = parseUciOption("option name Clear Hash type button");
  CHECK(o2 && o2->name == "Clear Hash");
}

TEST(session_probe_and_basic_search) {
  Env e("normal");
  CHECK(e.ready());
  auto caps = e.pool->capabilities();
  CHECK(caps.known && caps.eloSupported && caps.eloMin == 1320 && caps.eloMax == 3190);
  CHECK_EQ(e.pool->version(), std::string("FakeFish 1.0"));
  std::optional<Result<SearchResult>> out;
  e.pool->submit(req(SearchPurpose::Move, 0, 60), [&](Result<SearchResult> r) { out = std::move(r); });
  CHECK(e.waitUntil([&] { return out.has_value(); }));
  CHECK(out && out->ok());
  if (out && out->ok()) {
    CHECK(out->value().bestMove.has_value());
    CHECK(!out->value().truncated);
    CHECK(!out->value().lines.empty());
    CHECK(Move::parseUci(*out->value().bestMove).has_value());
  }
}

TEST(callback_never_synchronous_and_validation_errors) {
  Env e("normal");
  CHECK(e.ready());
  bool called = false;
  e.pool->submit(req(SearchPurpose::Move, 0, 0), [&](Result<SearchResult> r) { called = true; CHECK(!r.ok()); CHECK_EQ(r.error().code, std::string("INVALID_REQUEST")); });
  CHECK(!called);  // ENG: never invoked from inside submit()
  CHECK(e.waitUntil([&] { return called; }));
  std::string code;
  auto r = req(SearchPurpose::Move, 0, 50);
  r.elo = 900;
  e.pool->submit(r, [&](Result<SearchResult> x) { code = x.ok() ? "ok" : x.error().code; });
  CHECK(e.waitUntil([&] { return !code.empty(); }));
  CHECK_EQ(code, std::string("ENGINE_ELO_OUT_OF_RANGE"));  // ENG-07: probed range enforced
}

TEST(soft_deadline_salvages_best_so_far) {
  Env e("slow");  // fake engine only stops on `stop`
  CHECK(e.ready());
  std::optional<Result<SearchResult>> out;
  auto r = req(SearchPurpose::Move, 0, 5000);
  r.softDeadlineMs = 150;
  e.pool->submit(r, [&](Result<SearchResult> x) { out = std::move(x); });
  CHECK(e.waitUntil([&] { return out.has_value(); }));
  CHECK(out && out->ok());
  if (out && out->ok()) {
    CHECK(out->value().truncated);                 // ENG-04: best-so-far is returned, not an error
    CHECK(out->value().bestMove.has_value());
    CHECK(out->value().completedDepth > 0);
  }
}

TEST(ignored_stop_kills_and_respawns) {
  Env e("ignore_stop", 1, 64, 200);
  CHECK(e.ready());
  std::optional<Result<SearchResult>> out;
  auto r = req(SearchPurpose::Move, 0, 60000);
  r.softDeadlineMs = 100;
  e.pool->submit(r, [&](Result<SearchResult> x) { out = std::move(x); });
  CHECK(e.waitUntil([&] { return out.has_value(); }));
  CHECK(out && !out->ok());
  if (out && !out->ok()) CHECK_EQ(out->error().code, std::string("SEARCH_TIMEOUT"));
  CHECK(e.metrics.get("kc_engine_restarts_total") >= 1);  // ENG-02: desynced process is never reused
  CHECK(e.waitUntil([&] { return e.pool->idleSessions() == 1; }, 6000));  // respawned
}

TEST(engine_crash_mid_search_fails_job_and_recovers) {
  Env e("crash_on_go");
  CHECK(e.ready());
  std::optional<Result<SearchResult>> out;
  e.pool->submit(req(SearchPurpose::Move, 0, 100), [&](Result<SearchResult> x) { out = std::move(x); });
  CHECK(e.waitUntil([&] { return out.has_value(); }));
  CHECK(out && !out->ok());
  if (out && !out->ok()) CHECK_EQ(out->error().code, std::string("ENGINE_UNAVAILABLE"));  // ENG-01: no process crash
  setenv("KC_FAKE_MODE", "normal", 1);  // the respawned engine behaves
  CHECK(e.waitUntil([&] { return e.pool->idleSessions() == 1; }, 6000));
  std::optional<Result<SearchResult>> again;
  e.pool->submit(req(SearchPurpose::Move, 0, 50), [&](Result<SearchResult> x) { again = std::move(x); });
  CHECK(e.waitUntil([&] { return again.has_value(); }));
  CHECK(again && again->ok());
}

TEST(missing_binary_is_unavailable_not_crash) {
  EpollLoop loop;
  EnginePoolOptions o;
  o.session.path = "/nonexistent/engine";
  o.poolSize = 1;
  EnginePool pool(loop, o);
  pool.start();
  loop.runFor(150);
  CHECK(!pool.healthy());
  std::string code;
  pool.submit(req(SearchPurpose::Move, 0, 50), [&](Result<SearchResult> x) { code = x.ok() ? "ok" : x.error().code; });
  loop.runFor(100);
  CHECK_EQ(code, std::string("ENGINE_UNAVAILABLE"));
  pool.shutdown();
}

TEST(startup_timeout_marks_dead) {
  Env e("silent_start");
  e.loop.runFor(900);
  CHECK(!e.pool->healthy());
}

TEST(stale_bestmove_never_answers_next_search) {
  Env e("double_bestmove", 1, 64, 500);
  CHECK(e.ready());
  std::optional<Result<SearchResult>> first;
  auto r1 = req(SearchPurpose::Move, 0, 5000);
  r1.softDeadlineMs = 100;
  e.pool->submit(r1, [&](Result<SearchResult> x) { first = std::move(x); });
  CHECK(e.waitUntil([&] { return first.has_value(); }));
  // a different position: if the stale second bestmove leaked, the answer would belong to the old position
  const char* other = "rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq e3 0 1";
  std::optional<Result<SearchResult>> second;
  e.pool->submit(req(SearchPurpose::Move, 0, 200, "o", other), [&](Result<SearchResult> x) { second = std::move(x); });
  CHECK(e.waitUntil([&] { return second.has_value(); }));
  CHECK(second && second->ok());
  if (second && second->ok() && second->value().bestMove) {
    auto pos = Position::fromFen(other).value();
    CHECK(pos.isLegal(*Move::parseUci(*second->value().bestMove)));  // ENG-02
    CHECK(!second->value().truncated);
  }
}

TEST(garbage_output_is_ignored) {
  Env e("garbage");
  CHECK(e.ready());
  std::optional<Result<SearchResult>> out;
  e.pool->submit(req(SearchPurpose::Move, 0, 80), [&](Result<SearchResult> x) { out = std::move(x); });
  CHECK(e.waitUntil([&] { return out.has_value(); }));
  CHECK(out && out->ok());
}

TEST(cancel_running_search_frees_engine_and_never_calls_back) {
  Env e("slow");
  CHECK(e.ready());
  bool called = false;
  auto r = req(SearchPurpose::Move, 0, 60000);
  r.softDeadlineMs = 30000;
  JobId id = e.pool->submit(r, [&](Result<SearchResult>) { called = true; });
  e.loop.runFor(150);  // search is running
  e.pool->cancel(id);
  CHECK(e.waitUntil([&] { return e.pool->idleSessions() == 1; }));  // ENG-05: engine is free immediately after stop
  e.loop.runFor(100);
  CHECK(!called);
  std::optional<Result<SearchResult>> next;
  auto r2 = req(SearchPurpose::Move, 0, 5000);
  r2.softDeadlineMs = 100;
  e.pool->submit(r2, [&](Result<SearchResult> x) { next = std::move(x); });
  CHECK(e.waitUntil([&] { return next.has_value(); }));
  CHECK(next && next->ok());
}

TEST(cancel_queued_job) {
  Env e("slow");
  CHECK(e.ready());
  auto blocker = req(SearchPurpose::Move, 0, 60000, "a");
  blocker.softDeadlineMs = 400;
  e.pool->submit(blocker, [](Result<SearchResult>) {});
  e.loop.runFor(80);
  bool called = false;
  JobId id = e.pool->submit(req(SearchPurpose::Analysis, 5, 0, "b"), [&](Result<SearchResult>) { called = true; });
  CHECK_EQ(e.pool->queueDepth(), 1u);
  e.pool->cancel(id);
  CHECK_EQ(e.pool->queueDepth(), 0u);
  e.loop.runFor(600);
  CHECK(!called);
}

TEST(queue_full_and_owner_limit_are_busy_with_retry_after) {
  Env e("slow", 1, 2);
  CHECK(e.ready());
  std::vector<std::string> codes(6);
  std::vector<int> retry(6, 0);
  for (int i = 0; i < 6; ++i) {
    auto r = req(SearchPurpose::Analysis, 5, 0, "owner" + std::to_string(i), std::string(kStart) + "");
    r.multiPv = 1;
    r.limits.depth = 5 + i;  // distinct keys, no coalescing
    r.softDeadlineMs = 300;
    e.pool->submit(r, [&, i](Result<SearchResult> x) { codes[i] = x.ok() ? "ok" : x.error().code; if (!x.ok()) retry[i] = x.error().retryAfterMs; });
  }
  e.loop.runFor(100);
  int busy = 0;
  for (int i = 0; i < 6; ++i) if (codes[i] == "ENGINE_BUSY") { ++busy; CHECK(retry[i] > 0); }
  CHECK(busy >= 3);  // ENG-03: overflow is rejected with Retry-After, never a crash
  std::string c2;
  for (int k = 0; k < 3; ++k) {
    auto r = req(SearchPurpose::Analysis, 30 + k, 0, "same");
    e.pool->submit(r, [&](Result<SearchResult> x) { if (!x.ok() && x.error().code == "ENGINE_BUSY") c2 = "busy"; });
  }
  e.loop.runFor(100);
  CHECK_EQ(c2, std::string("busy"));  // per-owner limit (2)
  e.loop.runFor(2500);
}

TEST(move_jobs_have_priority_over_analysis) {
  Env e("normal");
  CHECK(e.ready());
  std::vector<std::string> order;
  auto blocker = req(SearchPurpose::Move, 0, 150, "x");
  e.pool->submit(blocker, [&](Result<SearchResult>) { order.push_back("blocker"); });
  e.loop.runFor(40);
  e.pool->submit(req(SearchPurpose::Analysis, 3, 0, "a"), [&](Result<SearchResult>) { order.push_back("analysis"); });
  e.pool->submit(req(SearchPurpose::Move, 0, 40, "m"), [&](Result<SearchResult>) { order.push_back("move"); });
  CHECK(e.waitUntil([&] { return order.size() == 3; }));
  CHECK_EQ(order[1], std::string("move"));
  CHECK_EQ(order[2], std::string("analysis"));
}

TEST(cache_and_coalescing) {
  Env e("normal");
  CHECK(e.ready());
  int done = 0;
  std::vector<bool> fromCache;
  auto r = req(SearchPurpose::Analysis, 4, 0, "u1");
  e.pool->submit(r, [&](Result<SearchResult> x) { ++done; fromCache.push_back(x.ok() && x.value().fromCache); });
  auto r2 = req(SearchPurpose::Analysis, 4, 0, "u2");
  e.pool->submit(r2, [&](Result<SearchResult> x) { ++done; fromCache.push_back(x.ok() && x.value().fromCache); });
  CHECK(e.waitUntil([&] { return done == 2; }));
  CHECK_EQ(e.metrics.get("kc_engine_searches_total"), 1.0);   // coalesced into one search
  CHECK_EQ(e.metrics.get("kc_engine_coalesced_total"), 1.0);
  auto r3 = req(SearchPurpose::Analysis, 4, 0, "u3");
  e.pool->submit(r3, [&](Result<SearchResult> x) { ++done; fromCache.push_back(x.ok() && x.value().fromCache); });
  CHECK(e.waitUntil([&] { return done == 3; }));
  CHECK(fromCache.back());
  CHECK_EQ(e.metrics.get("kc_engine_searches_total"), 1.0);   // served from cache
}

TEST(options_sent_only_when_changed) {
  std::string log = "/tmp/kc_fake_" + std::to_string(getpid()) + ".log";
  std::remove(log.c_str());
  setenv("KC_FAKE_LOG", log.c_str(), 1);
  {
    Env e("normal");
    CHECK(e.ready());
    for (int i = 0; i < 3; ++i) {
      bool done = false;
      auto r = req(SearchPurpose::Move, 0, 30);
      r.gameKey = "g1";
      e.pool->submit(r, [&](Result<SearchResult>) { done = true; });
      CHECK(e.waitUntil([&] { return done; }));
    }
  }
  unsetenv("KC_FAKE_LOG");
  std::ifstream f(log);
  std::string line;
  int multipv = 0, newgame = 0, limit = 0;
  while (std::getline(f, line)) {
    if (line.rfind("setoption name MultiPV", 0) == 0) ++multipv;
    if (line == "ucinewgame") ++newgame;
    if (line.rfind("setoption name UCI_LimitStrength", 0) == 0) ++limit;
  }
  CHECK_EQ(multipv, 1);   // ENG-10
  CHECK_EQ(newgame, 1);
  CHECK_EQ(limit, 1);
  std::remove(log.c_str());
}

TEST(elo_unsupported_when_engine_lacks_options) {
  setenv("KC_FAKE_NO_ELO", "1", 1);
  {
    Env e("normal");
    CHECK(e.ready());
    std::string code;
    auto r = req(SearchPurpose::Move, 0, 50);
    r.elo = 2000;
    e.pool->submit(r, [&](Result<SearchResult> x) { code = x.ok() ? "ok" : x.error().code; });
    CHECK(e.waitUntil([&] { return !code.empty(); }));
    CHECK_EQ(code, std::string("ENGINE_ELO_UNSUPPORTED"));
  }
  unsetenv("KC_FAKE_NO_ELO");
}

TEST(two_sessions_run_in_parallel) {
  Env e("normal", 2);
  CHECK(e.waitUntil([&] { return e.pool->idleSessions() == 2; }));
  int done = 0;
  int64_t t0 = e.loop.nowMs();
  for (int i = 0; i < 2; ++i) e.pool->submit(req(SearchPurpose::Move, 0, 200, "p" + std::to_string(i)), [&](Result<SearchResult>) { ++done; });
  CHECK(e.waitUntil([&] { return done == 2; }));
  CHECK(e.loop.nowMs() - t0 < 380);
}

int main() {
  Log::setLevel(LogLevel::Off);
  return kct::runAll("engine");
}
