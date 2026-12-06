#include "transport/http_routes.hpp"

#include "application/protocol_parser.hpp"

namespace kc {

int httpStatusForError(const std::string& code) {
  if (code == "RATE_LIMITED") return 429;
  if (code == "ENGINE_BUSY" || code == "ENGINE_UNAVAILABLE") return 503;
  if (code == "INVALID_JSON" || code == "INVALID_MESSAGE" || code == "INVALID_PAYLOAD" || code == "INVALID_FEN" ||
      code == "TERMINAL_POSITION" || code == "ENGINE_ELO_UNSUPPORTED" || code == "ENGINE_ELO_OUT_OF_RANGE" || code == "INVALID_REQUEST")
    return 400;
  return 500;
}

static HttpResponse errorResponse(const Error& e) {
  HttpResponse r;
  r.status = httpStatusForError(e.code);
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

void registerHealthRoutes(HttpWsServer& server, IEngineGateway* engine, Metrics* metrics) {
  server.route("GET", "/api/health/live", [](const HttpRequest&, const std::string&, HttpResponder resp) {
    HttpResponse r;
    r.body = R"({"status":"ok"})";
    resp.reply(std::move(r));
  });
  server.route("GET", "/api/health/ready", [engine](const HttpRequest&, const std::string&, HttpResponder resp) {
    HttpResponse r;
    bool ok = engine && engine->healthy();
    Json j = Json::object();
    j["status"] = ok ? "ready" : "not_ready";
    Json e = Json::object();
    e["healthy"] = ok;
    e["version"] = engine ? Json(engine->version()) : Json();
    j["engine"] = std::move(e);
    r.status = ok ? 200 : 503;
    r.body = j.dump();
    resp.reply(std::move(r));
  });
  server.route("GET", "/metrics", [metrics](const HttpRequest&, const std::string&, HttpResponder resp) {
    HttpResponse r;
    r.contentType = "text/plain; version=0.0.4";
    r.body = metrics ? metrics->render() : "";
    resp.reply(std::move(r));
  });
}

void registerAnalysisRoute(HttpWsServer& server, AnalysisService& analysis) {
  AnalysisService* svc = &analysis;
  server.route("POST", "/api/analysis", [svc](const HttpRequest& req, const std::string& ip, HttpResponder resp) {
    auto body = Json::parse(req.body, 8);
    if (!body || !body.value().isObject()) { resp.reply(errorResponse(makeError("INVALID_JSON", "body must be a JSON object"))); return; }
    Json wrapped = Json::object();
    wrapped["v"] = 1;
    wrapped["type"] = "analysis.request";
    wrapped["payload"] = body.value();
    auto parsed = parseClientMessage(wrapped.dump());
    if (!parsed) { resp.reply(errorResponse(parsed.error())); return; }
    AnalysisCmd cmd = std::get<AnalysisCmd>(parsed.value().cmd);
    JobId id = svc->requestDetached(ip, cmd, [resp](Result<Json> r) {
      if (!r) { resp.reply(errorResponse(r.error())); return; }
      HttpResponse ok;
      ok.body = r.value().dump();
      resp.reply(std::move(ok));
    });
    if (id != 0) resp.onClientClose([svc, id] { svc->cancelDetached(id); });  // client left: stop the search
  });
}

}  // namespace kc
