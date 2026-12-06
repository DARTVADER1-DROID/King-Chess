#include "transport/account_routes.hpp"

#include <algorithm>

#include "util/crypto.hpp"

namespace kc {
namespace {

int statusFor(const std::string& code) {
  if (code == "INVALID_USERNAME" || code == "INVALID_EMAIL" || code == "INVALID_PASSWORD" || code == "INVALID_JSON" || code == "INVALID_PAYLOAD") return 400;
  if (code == "INVALID_CREDENTIALS" || code == "UNAUTHENTICATED") return 401;
  if (code == "CSRF_INVALID" || code == "ORIGIN_NOT_ALLOWED") return 403;
  if (code == "EMAIL_TAKEN" || code == "USERNAME_TAKEN") return 409;
  if (code == "UNSUPPORTED_MEDIA_TYPE") return 415;
  if (code == "RATE_LIMITED") return 429;
  if (code == "BUSY") return 503;
  return 500;
}

HttpResponse errorResponse(const Error& e) {
  HttpResponse r;
  r.status = statusFor(e.code);
  Json j = Json::object();
  j["code"] = e.code;
  j["message"] = e.message;
  if (e.retryAfterMs > 0) {
    j["retryAfterMs"] = e.retryAfterMs;
    r.headers.push_back({"Retry-After", std::to_string((e.retryAfterMs + 999) / 1000)});
  }
  r.body = j.dump();
  return r;
}

std::string cookieValue(const HttpRequest& req, const std::string& name) {
  const std::string* h = req.header("cookie");
  if (!h) return "";
  size_t pos = 0;
  while (pos < h->size()) {
    size_t e = h->find(';', pos);
    if (e == std::string::npos) e = h->size();
    std::string part = h->substr(pos, e - pos);
    size_t a = part.find_first_not_of(' ');
    if (a != std::string::npos) {
      part = part.substr(a);
      if (part.rfind(name + "=", 0) == 0) return part.substr(name.size() + 1);
    }
    pos = e + 1;
  }
  return "";
}

Json playerJson(const Player& p) {
  Json j = Json::object();
  j["id"] = p.id;
  j["username"] = p.username;
  j["email"] = p.email;
  return j;
}

}  // namespace

void registerAccountRoutes(HttpWsServer& server, AccountService& accounts, AccountRouteOptions opts) {
  AccountService* svc = &accounts;
  auto sessionCookie = [opts](const std::string& token, int maxAge) {
    std::string c = "kc_session=" + token + "; Path=/; HttpOnly; Max-Age=" + std::to_string(maxAge) + "; SameSite=" + opts.sameSite;
    if (opts.cookieSecure) c += "; Secure";
    return c;
  };
  auto originOk = [opts](const HttpRequest& req) {
    const std::string* o = req.header("origin");
    return !o || std::find(opts.allowedOrigins.begin(), opts.allowedOrigins.end(), *o) != opts.allowedOrigins.end();
  };
  // returns the parsed JSON object body or an error response
  auto jsonBody = [](const HttpRequest& req) -> Result<Json> {
    const std::string* ct = req.header("content-type");
    if (!ct || toLower(*ct).rfind("application/json", 0) != 0) return makeError("UNSUPPORTED_MEDIA_TYPE", "Content-Type must be application/json");
    auto j = Json::parse(req.body, 6);
    if (!j || !j.value().isObject()) return makeError("INVALID_JSON", "body must be a JSON object");
    return j.value();
  };
  auto str = [](const Json& o, const char* k) { const Json* v = o.find(k); return v && v->isString() ? v->str() : std::string(); };

  auto authReply = [sessionCookie, opts](HttpResponder resp, Result<AuthResult> r, int okStatus) {
    if (!r) { resp.reply(errorResponse(r.error())); return; }
    HttpResponse out;
    out.status = okStatus;
    Json j = Json::object();
    j["player"] = playerJson(r.value().player);
    j["csrfToken"] = r.value().csrfToken;
    out.body = j.dump();
    out.headers.push_back({"Set-Cookie", sessionCookie(r.value().sessionToken, opts.sessionTtlSeconds)});
    resp.reply(std::move(out));
  };

  server.route("POST", "/api/accounts/register", [=](const HttpRequest& req, const std::string& ip, HttpResponder resp) {
    if (!originOk(req)) return resp.reply(errorResponse(makeError("ORIGIN_NOT_ALLOWED", "origin not allowed")));
    auto body = jsonBody(req);
    if (!body) return resp.reply(errorResponse(body.error()));
    svc->registerPlayer(ip, str(body.value(), "username"), str(body.value(), "email"), str(body.value(), "password"),
                        [=](Result<AuthResult> r) { authReply(resp, std::move(r), 201); });
  });

  server.route("POST", "/api/accounts/login", [=](const HttpRequest& req, const std::string& ip, HttpResponder resp) {
    if (!originOk(req)) return resp.reply(errorResponse(makeError("ORIGIN_NOT_ALLOWED", "origin not allowed")));
    auto body = jsonBody(req);
    if (!body) return resp.reply(errorResponse(body.error()));
    svc->login(ip, str(body.value(), "email"), str(body.value(), "password"), cookieValue(req, "kc_session"),
               [=](Result<AuthResult> r) { authReply(resp, std::move(r), 200); });
  });

  server.route("GET", "/api/accounts/me", [=](const HttpRequest& req, const std::string&, HttpResponder resp) {
    auto a = svc->authenticate(cookieValue(req, "kc_session"));
    authReply(resp, std::move(a), 200);
  });

  server.route("POST", "/api/accounts/logout", [=](const HttpRequest& req, const std::string&, HttpResponder resp) {
    if (!originOk(req)) return resp.reply(errorResponse(makeError("ORIGIN_NOT_ALLOWED", "origin not allowed")));
    std::string token = cookieValue(req, "kc_session");
    auto a = svc->authenticate(token);
    HttpResponse out;
    if (a) {
      const std::string* csrf = req.header("x-csrf-token");
      if (!csrf || !crypto::constantTimeEquals(*csrf, a.value().csrfToken)) return resp.reply(errorResponse(makeError("CSRF_INVALID", "missing or wrong CSRF token")));
      svc->logout(token);
    }
    out.status = 204;
    out.headers.push_back({"Set-Cookie", sessionCookie("", 0)});
    resp.reply(std::move(out));
  });

  server.route("DELETE", "/api/accounts/me", [=](const HttpRequest& req, const std::string&, HttpResponder resp) {
    if (!originOk(req)) return resp.reply(errorResponse(makeError("ORIGIN_NOT_ALLOWED", "origin not allowed")));
    std::string token = cookieValue(req, "kc_session");
    auto a = svc->authenticate(token);
    if (!a) return resp.reply(errorResponse(a.error()));
    const std::string* csrf = req.header("x-csrf-token");
    if (!csrf || !crypto::constantTimeEquals(*csrf, a.value().csrfToken)) return resp.reply(errorResponse(makeError("CSRF_INVALID", "missing or wrong CSRF token")));
    auto body = jsonBody(req);
    if (!body) return resp.reply(errorResponse(body.error()));
    svc->deleteAccount(token, str(body.value(), "password"), [=](Status st) {
      if (!st) return resp.reply(errorResponse(st.error()));
      HttpResponse out;
      out.status = 204;
      out.headers.push_back({"Set-Cookie", sessionCookie("", 0)});
      resp.reply(std::move(out));
    });
  });
}

}  // namespace kc
