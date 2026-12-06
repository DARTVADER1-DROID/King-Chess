#pragma once
#include "application/account_service.hpp"
#include "transport/server.hpp"

namespace kc {

struct AccountRouteOptions {
  std::vector<std::string> allowedOrigins;
  bool cookieSecure = true;
  std::string sameSite = "Lax";
  int sessionTtlSeconds = 14 * 24 * 3600;
};

// POST /api/accounts/register, POST /api/accounts/login, POST /api/accounts/logout,
// GET /api/accounts/me, DELETE /api/accounts/me
// State-changing requests need an allowed Origin; logout and delete also need X-CSRF-Token (SEC-05).
void registerAccountRoutes(HttpWsServer& server, AccountService& accounts, AccountRouteOptions opts);

}  // namespace kc
