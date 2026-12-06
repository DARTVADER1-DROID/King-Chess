#include "application/account_service.hpp"

#include <algorithm>

#include "util/crypto.hpp"

namespace kc {
namespace {
std::string lower(std::string s) {
  for (auto& c : s) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  return s;
}
bool validEmail(const std::string& e) {
  if (e.size() < 5 || e.size() > 254) return false;
  size_t at = e.find('@');
  if (at == std::string::npos || at == 0 || at != e.rfind('@') || at + 3 > e.size()) return false;
  size_t dot = e.find('.', at);
  if (dot == std::string::npos || dot == at + 1 || dot + 1 >= e.size()) return false;
  for (unsigned char c : e) if (c <= 0x20 || c >= 0x7f || c == ',' || c == ';' || c == '<' || c == '>' || c == '"') return false;
  return true;
}
}  // namespace

AccountService::AccountService(IClock& clock, IRandom& random, IPlayerRepository& players, ISessionStore& sessions,
                               IPasswordHasher& hasher, IWorkQueue& work, IIoLoop& loop, AccountLimits limits)
    : clock_(clock), random_(random), players_(players), sessions_(sessions), hasher_(hasher), work_(work), loop_(loop), limits_(limits),
      registerIp_(limits.registerPerIpPerHour, limits.registerPerIpPerHour / 3600.0),
      loginIp_(limits.loginPerIpPerMin, limits.loginPerIpPerMin / 60.0),
      loginIdent_(limits.loginPerIdentPerMin, limits.loginPerIdentPerMin / 60.0) {}

std::string AccountService::hashToken(const std::string& token) {
  auto h = crypto::sha256(token);
  return crypto::hexEncode(std::string_view(reinterpret_cast<const char*>(h.data()), h.size()));
}

Status AccountService::validate(const std::string& username, const std::string& email, const std::string& password) {
  if (username.size() < 3 || username.size() > 24) return makeError("INVALID_USERNAME", "username must be 3 to 24 characters");
  for (char c : username)
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-'))
      return makeError("INVALID_USERNAME", "username may contain letters, digits, _ and -");
  if (!validEmail(email)) return makeError("INVALID_EMAIL", "enter a valid email address");
  if (password.size() < 10 || password.size() > 128) return makeError("INVALID_PASSWORD", "password must be 10 to 128 characters");
  return okStatus();
}

AuthResult AccountService::startSession(const Player& p) {
  AuthResult r;
  r.player = p;
  r.sessionToken = random_.newToken();
  r.csrfToken = random_.newToken();
  SessionRecord s;
  s.tokenHash = hashToken(r.sessionToken);
  s.csrfToken = r.csrfToken;
  s.playerId = p.id;
  s.createdAtMs = clock_.unixMs();
  s.expiresAtMs = s.createdAtMs + limits_.sessionTtlMs;
  sessions_.put(std::move(s));
  return r;
}

void AccountService::registerPlayer(const std::string& ip, const std::string& username, const std::string& email, const std::string& password, AuthDone done) {
  int64_t retry = 0;
  if (!registerIp_.allow(ip, clock_.nowMs(), &retry)) return done(makeError("RATE_LIMITED", "too many sign-ups from this address", static_cast<int>(retry)));
  std::string mail = lower(email);
  if (auto v = validate(username, mail, password); !v) return done(v.error());
  bool queued = work_.submit([this, username, mail, password, done]() {
    std::string hash = hasher_.hash(password);  // heavy: off the loop
    loop_.post([this, username, mail, hash, done]() {
      Player p;
      p.id = random_.newId();
      p.username = username;
      p.email = mail;
      p.passwordHash = hash;
      p.createdAtMs = clock_.unixMs();
      auto created = players_.create(p);
      if (!created) return done(created.error());
      done(startSession(created.value()));
    });
  });
  if (!queued) done(makeError("BUSY", "the server is busy, try again shortly", 2000));
}

void AccountService::login(const std::string& ip, const std::string& email, const std::string& password, const std::string& previousToken, AuthDone done) {
  int64_t now = clock_.nowMs(), retry = 0;
  std::string mail = lower(email);
  if (!loginIp_.allow(ip, now, &retry) || !loginIdent_.allow(mail, now, &retry))
    return done(makeError("RATE_LIMITED", "too many login attempts", static_cast<int>(retry)));
  if (password.empty() || password.size() > 128 || mail.size() > 254) return done(makeError("INVALID_CREDENTIALS", "email or password is incorrect"));
  std::optional<Player> found = players_.findByEmail(mail);
  std::string stored = found ? found->passwordHash : hasher_.dummyHash();  // always verify once (SEC-03)
  bool queued = work_.submit([this, found, stored, password, previousToken, done]() {
    bool ok = hasher_.verify(password, stored);
    loop_.post([this, found, ok, previousToken, done]() {
      if (!found || !ok) return done(makeError("INVALID_CREDENTIALS", "email or password is incorrect"));
      if (!previousToken.empty()) sessions_.erase(hashToken(previousToken));  // rotation
      done(startSession(*found));
    });
  });
  if (!queued) done(makeError("BUSY", "the server is busy, try again shortly", 2000));
}

Result<AuthResult> AccountService::authenticate(const std::string& token) {
  if (token.empty() || token.size() > 128) return makeError("UNAUTHENTICATED", "sign in first");
  auto rec = sessions_.find(hashToken(token));
  if (!rec || rec->expiresAtMs <= clock_.unixMs()) {
    if (rec) sessions_.erase(rec->tokenHash);
    return makeError("UNAUTHENTICATED", "sign in first");
  }
  auto p = players_.findById(rec->playerId);
  if (!p) return makeError("UNAUTHENTICATED", "sign in first");
  AuthResult r;
  r.player = *p;
  r.sessionToken = token;
  r.csrfToken = rec->csrfToken;
  return r;
}

void AccountService::logout(const std::string& token) {
  if (!token.empty()) sessions_.erase(hashToken(token));
}

void AccountService::deleteAccount(const std::string& token, const std::string& password, Done done) {
  auto auth = authenticate(token);
  if (!auth) return done(auth.error());
  Player p = auth.value().player;
  bool queued = work_.submit([this, p, password, done]() {
    bool ok = hasher_.verify(password, p.passwordHash);
    loop_.post([this, p, ok, done]() {
      if (!ok) return done(makeError("INVALID_CREDENTIALS", "password is incorrect"));
      sessions_.eraseAllFor(p.id);
      players_.remove(p.id);
      done(okStatus());
    });
  });
  if (!queued) done(makeError("BUSY", "the server is busy, try again shortly", 2000));
}

size_t AccountService::purgeExpired() { return sessions_.purgeExpired(clock_.unixMs()); }

}  // namespace kc
