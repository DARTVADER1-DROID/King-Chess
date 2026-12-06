#pragma once
// Accounts: register, login, session, logout, delete. Closes SEC-03 to SEC-07:
//  * login always spends one password verification, against a dummy hash for unknown accounts
//  * hashing runs on a bounded worker queue, never on the event loop
//  * per-IP and per-identifier rate limits
//  * session tokens are rotated on login, stored only as hashes, expired sessions are purged
#include <functional>

#include "application/account_ports.hpp"
#include "application/ports.hpp"
#include "util/clock.hpp"
#include "util/rate_limiter.hpp"

namespace kc {

struct AccountLimits {
  int64_t sessionTtlMs = 14LL * 24 * 3600 * 1000;
  int registerPerIpPerHour = 10;
  int loginPerIpPerMin = 20;
  int loginPerIdentPerMin = 5;
};

struct AuthResult {
  Player player;
  std::string sessionToken;  // goes into the cookie
  std::string csrfToken;     // returned in the body, echoed in X-CSRF-Token
};

class AccountService {
 public:
  using AuthDone = std::function<void(Result<AuthResult>)>;
  using Done = std::function<void(Status)>;

  AccountService(IClock& clock, IRandom& random, IPlayerRepository& players, ISessionStore& sessions,
                 IPasswordHasher& hasher, IWorkQueue& work, IIoLoop& loop, AccountLimits limits = {});

  void registerPlayer(const std::string& ip, const std::string& username, const std::string& email, const std::string& password, AuthDone done);
  // previousToken: the caller's current cookie, revoked when login succeeds (rotation)
  void login(const std::string& ip, const std::string& email, const std::string& password, const std::string& previousToken, AuthDone done);
  Result<AuthResult> authenticate(const std::string& token);  // csrfToken is filled, sessionToken echoes the input
  void logout(const std::string& token);
  void deleteAccount(const std::string& token, const std::string& password, Done done);
  size_t purgeExpired();

 private:
  AuthResult startSession(const Player& p);
  static std::string hashToken(const std::string& token);
  static Status validate(const std::string& username, const std::string& email, const std::string& password);

  IClock& clock_;
  IRandom& random_;
  IPlayerRepository& players_;
  ISessionStore& sessions_;
  IPasswordHasher& hasher_;
  IWorkQueue& work_;
  IIoLoop& loop_;
  AccountLimits limits_;
  KeyedRateLimiter registerIp_, loginIp_, loginIdent_;
};

}  // namespace kc
