#include <atomic>

#include "application/account_service.hpp"
#include "fakes.hpp"
#include "infrastructure/epoll_loop.hpp"
#include "infrastructure/memory_account_store.hpp"
#include "infrastructure/pbkdf2_hasher.hpp"
#include "infrastructure/thread_pool.hpp"
#include "kc_test.hpp"
#include "util/log.hpp"

using namespace kc;
using namespace kct;

struct CountingHasher final : IPasswordHasher {
  Pbkdf2Hasher inner{1000};
  mutable std::atomic<int> verifies{0};
  std::string hash(const std::string& p) const override { return inner.hash(p); }
  bool verify(const std::string& p, const std::string& s) const override { ++verifies; return inner.verify(p, s); }
  std::string dummyHash() const override { return inner.dummyHash(); }
};
struct InlineWork final : IWorkQueue {
  bool full = false;
  bool submit(std::function<void()> j) override { if (full) return false; j(); return true; }
};

static std::string ec(const Result<AuthResult>& r) { return r.ok() ? std::string("ok") : r.error().code; }

static AuthResult must(Result<AuthResult> r) {
  if (!r.ok()) { std::printf("    expected success: %s\n", r.error().code.c_str()); std::abort(); }
  return std::move(r.value());
}

struct A {
  FakeTime time;
  SeqRandom rnd;
  ImmediateLoop loop;
  MemoryPlayerRepository players;
  MemorySessionStore sessions;
  CountingHasher hasher;
  InlineWork work;
  std::unique_ptr<AccountService> svc;
  explicit A(AccountLimits l = {}) { svc = std::make_unique<AccountService>(time, rnd, players, sessions, hasher, work, loop, l); }

  Result<AuthResult> reg(const char* user = "alice", const char* mail = "Alice@Example.com", const char* pw = "correct horse battery", const char* ip = "1.1.1.1") {
    std::optional<Result<AuthResult>> out;
    svc->registerPlayer(ip, user, mail, pw, [&](Result<AuthResult> r) { out = std::move(r); });
    return *out;
  }
  Result<AuthResult> login(const char* mail, const char* pw, const std::string& prev = "", const char* ip = "1.1.1.1") {
    std::optional<Result<AuthResult>> out;
    svc->login(ip, mail, pw, prev, [&](Result<AuthResult> r) { out = std::move(r); });
    return *out;
  }
};

TEST(register_validates_and_normalises) {
  A a;
  auto ok = a.reg();
  CHECK(ok.ok());
  CHECK_EQ(ok.value().player.email, std::string("alice@example.com"));
  CHECK(!ok.value().sessionToken.empty() && !ok.value().csrfToken.empty());
  CHECK(!ok.value().player.passwordHash.empty() && ok.value().player.passwordHash.find("correct") == std::string::npos);
  CHECK(!a.reg("alice", "other@example.com").ok());  // username taken (case-insensitive below)
  CHECK_EQ(ec(a.reg("ALICE", "other@example.com")), std::string("USERNAME_TAKEN"));
  CHECK_EQ(ec(a.reg("bob", "alice@example.com")), std::string("EMAIL_TAKEN"));
  CHECK_EQ(ec(a.reg("x", "b@example.com")), std::string("INVALID_USERNAME"));
  CHECK_EQ(ec(a.reg("bo b", "b@example.com")), std::string("INVALID_USERNAME"));
  CHECK_EQ(ec(a.reg("bobby", "not-an-email")), std::string("INVALID_EMAIL"));
  CHECK_EQ(ec(a.reg("bobby", "b@example.com", "short")), std::string("INVALID_PASSWORD"));
  CHECK_EQ(ec(a.reg("bobby", "b@example.com", std::string(129, 'p').c_str())), std::string("INVALID_PASSWORD"));
}

TEST(login_runs_exactly_one_verification_for_known_and_unknown_accounts) {  // SEC-03
  A a;
  a.reg();
  int before = a.hasher.verifies;
  auto good = a.login("alice@example.com", "correct horse battery");
  CHECK(good.ok());
  CHECK_EQ(a.hasher.verifies - before, 1);
  before = a.hasher.verifies;
  auto wrongPw = a.login("alice@example.com", "wrong password!!");
  CHECK_EQ(a.hasher.verifies - before, 1);
  before = a.hasher.verifies;
  auto unknown = a.login("nobody@example.com", "wrong password!!");
  CHECK_EQ(a.hasher.verifies - before, 1);  // same work: timing does not reveal registered emails
  CHECK(!wrongPw.ok() && !unknown.ok());
  CHECK_EQ(wrongPw.error().code, unknown.error().code);
  CHECK_EQ(wrongPw.error().message, unknown.error().message);
}

TEST(login_rate_limits_by_identifier_and_by_ip) {  // SEC-04
  AccountLimits l;
  l.loginPerIdentPerMin = 3;
  l.loginPerIpPerMin = 6;
  A a(l);
  a.reg();
  for (int i = 0; i < 3; ++i) CHECK_EQ(ec(a.login("alice@example.com", "nope nope nope", "", "2.2.2.2")), std::string("INVALID_CREDENTIALS"));
  auto limited = a.login("alice@example.com", "correct horse battery", "", "2.2.2.2");
  CHECK(!limited.ok() && limited.error().code == "RATE_LIMITED" && limited.error().retryAfterMs > 0);
  for (int i = 0; i < 3; ++i) a.login(("u" + std::to_string(i) + "@example.com").c_str(), "x", "", "2.2.2.2");
  CHECK_EQ(ec(a.login("fresh@example.com", "x", "", "2.2.2.2")), std::string("RATE_LIMITED"));  // per-IP budget
  a.time.advance(61000);
}

TEST(register_rate_limit_and_busy_queue) {
  AccountLimits l;
  l.registerPerIpPerHour = 2;
  A a(l);
  CHECK(a.reg("user1", "u1@example.com", "correct horse battery", "3.3.3.3").ok());
  CHECK(a.reg("user2", "u2@example.com", "correct horse battery", "3.3.3.3").ok());
  CHECK_EQ(ec(a.reg("user3", "u3@example.com", "correct horse battery", "3.3.3.3")), std::string("RATE_LIMITED"));
  a.work.full = true;
  auto busy = a.reg("user4", "u4@example.com", "correct horse battery", "4.4.4.4");
  CHECK(!busy.ok() && busy.error().code == "BUSY" && busy.error().retryAfterMs > 0);  // bounded queue, never blocks the loop
  CHECK_EQ(ec(a.login("u1@example.com", "x", "", "9.9.9.9")), std::string("BUSY"));
}

TEST(session_rotation_expiry_logout_and_purge) {  // SEC-06
  A a;
  auto first = must(a.reg());
  CHECK(a.svc->authenticate(first.sessionToken).ok());
  auto second = a.login("alice@example.com", "correct horse battery", first.sessionToken);
  CHECK(second.ok() && second.value().sessionToken != first.sessionToken);
  CHECK(!a.svc->authenticate(first.sessionToken).ok());  // old cookie revoked on login
  CHECK(a.svc->authenticate(second.value().sessionToken).ok());
  CHECK_EQ(a.svc->authenticate(second.value().sessionToken).value().csrfToken, second.value().csrfToken);
  CHECK(!a.svc->authenticate("").ok() && !a.svc->authenticate("garbage").ok());
  a.svc->logout(second.value().sessionToken);
  CHECK(!a.svc->authenticate(second.value().sessionToken).ok());
  auto third = must(a.login("alice@example.com", "correct horse battery"));
  CHECK_EQ(a.sessions.size(), 1u);
  a.time.advance(15LL * 24 * 3600 * 1000);
  CHECK(!a.svc->authenticate(third.sessionToken).ok());  // expired
  auto fourth = must(a.login("alice@example.com", "correct horse battery"));
  a.time.advance(15LL * 24 * 3600 * 1000);
  CHECK_EQ(a.svc->purgeExpired(), 1u);
  (void)fourth;
}

TEST(session_tokens_are_stored_hashed) {
  A a;
  auto r = must(a.reg());
  CHECK(!a.sessions.find(r.sessionToken).has_value());  // lookup by raw token finds nothing
}

TEST(delete_account_needs_password_and_removes_everything) {
  A a;
  auto r = must(a.reg());
  std::optional<Status> st;
  a.svc->deleteAccount(r.sessionToken, "wrong password!!", [&](Status s) { st = std::move(s); });
  CHECK(st && !st->ok() && st->error().code == "INVALID_CREDENTIALS");
  CHECK(a.svc->authenticate(r.sessionToken).ok());
  a.svc->deleteAccount(r.sessionToken, "correct horse battery", [&](Status s) { st = std::move(s); });
  CHECK(st && st->ok());
  CHECK(!a.svc->authenticate(r.sessionToken).ok());
  CHECK(!a.players.findByEmail("alice@example.com").has_value());
}

TEST(pbkdf2_hasher_format_and_verification) {
  Pbkdf2Hasher h(2000);
  std::string a = h.hash("secret-password"), b = h.hash("secret-password");
  CHECK(a != b);  // random salt
  CHECK(a.rfind("pbkdf2-sha256$2000$", 0) == 0);
  CHECK(h.verify("secret-password", a) && !h.verify("secret-passworD", a));
  CHECK(!h.verify("x", "garbage") && !h.verify("x", "pbkdf2-sha256$0$AA==$AA==") && !h.verify("x", "pbkdf2-sha256$5$%%%$%%%"));
  CHECK(!h.verify("x", h.dummyHash()));
}

TEST(thread_pool_runs_jobs_off_the_loop_and_is_bounded) {
  EpollLoop loop;
  ThreadPool pool(2, 3);
  std::atomic<int> done{0};
  std::atomic<std::thread::id> worker{};
  auto mainId = std::this_thread::get_id();
  bool accepted = true;
  for (int i = 0; i < 3; ++i) accepted = accepted && pool.submit([&] { worker = std::this_thread::get_id(); loop.post([&] { ++done; }); });
  CHECK(accepted);
  int64_t end = loop.nowMs() + 2000;
  while (done < 3 && loop.nowMs() < end) loop.runFor(20);
  CHECK_EQ(done.load(), 3);
  CHECK(worker.load() != mainId);
  std::atomic<bool> release{false};
  int rejected = 0;
  for (int i = 0; i < 10; ++i) if (!pool.submit([&] { while (!release) std::this_thread::yield(); })) ++rejected;
  CHECK(rejected >= 1);  // bounded queue
  release = true;
}

int main() {
  Log::setLevel(LogLevel::Off);
  return kct::runAll("accounts");
}
