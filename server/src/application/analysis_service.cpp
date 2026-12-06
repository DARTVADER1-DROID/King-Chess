#include "application/analysis_service.hpp"

#include "application/protocol_json.hpp"
#include "domain/position.hpp"

namespace kc {

AnalysisService::AnalysisService(IClock& clock, IEngineGateway& engine, IEngineAccessPolicy& policy, IEventPublisher& events,
                                 AnalysisLimits limits, Metrics* metrics)
    : clock_(clock), engine_(engine), policy_(policy), events_(events), limits_(limits), metrics_(metrics),
      perSession_(limits.perSessionPerMin, limits.perSessionPerMin / 60.0),
      perIp_(limits.perIpPerMin, limits.perIpPerMin / 60.0) {}

void AnalysisService::onConnected(ConnectionId conn, const std::string& ip) { ip_[conn] = ip; }

void AnalysisService::onDisconnected(ConnectionId conn) {
  auto it = inflight_.find(conn);
  if (it != inflight_.end()) { engine_.cancel(it->second); inflight_.erase(it); }
  ip_.erase(conn);
}

Result<SearchRequest> AnalysisService::prepare(const AnalysisCmd& cmd, const std::string& owner) {
  auto pos = Position::fromFen(cmd.fen);
  if (!pos) return pos.error();
  if (!pos.value().hasLegalMove()) return makeError("TERMINAL_POSITION", "the position has no legal moves");
  int depth = cmd.depth > 0 ? cmd.depth : limits_.defaultDepth;
  if (depth > limits_.maxDepth) return makeError("INVALID_PAYLOAD", "depth must be at most " + std::to_string(limits_.maxDepth));
  if (cmd.multiPv > limits_.maxMultiPv) return makeError("INVALID_PAYLOAD", "multiPv must be at most " + std::to_string(limits_.maxMultiPv));
  SearchRequest r;
  r.fen = pos.value().toFen();  // normalised: only text we generated is sent to the engine
  r.purpose = SearchPurpose::Analysis;
  r.limits.depth = depth;
  r.limits.nodes = limits_.nodesCap;
  r.multiPv = cmd.multiPv;
  r.elo = cmd.elo;
  r.softDeadlineMs = limits_.maxMs;
  r.ownerKey = owner;
  return r;
}

Status AnalysisService::admit(const std::string& sessionKey, const std::string& ip) {
  int64_t now = clock_.nowMs();
  int64_t retry = 0;
  // session budget first: requests rejected for one noisy session must not drain the shared IP budget
  if (!sessionKey.empty() && !perSession_.allow(sessionKey, now, &retry)) {
    if (metrics_) metrics_->inc("kc_rate_limited_total{scope=\"analysis_session\"}");
    return makeError("RATE_LIMITED", "too many analysis requests", static_cast<int>(retry));
  }
  if (!perIp_.allow(ip, now, &retry)) {
    if (metrics_) metrics_->inc("kc_rate_limited_total{scope=\"analysis_ip\"}");
    return makeError("RATE_LIMITED", "too many analysis requests from this address", static_cast<int>(retry));
  }
  return okStatus();
}

void AnalysisService::request(const Ctx& c, const AnalysisCmd& cmd) {
  auto fail = [&](const Error& e) { events_.send(c.conn, proto::errorMessage(c.reqId, e)); };
  if (!policy_.engineAccessAllowed(c.conn)) return fail(makeError("ANALYSIS_LOCKED_IN_GAME", "engine analysis is not available during a live game"));
  std::string ip = ip_.count(c.conn) ? ip_[c.conn] : "";
  if (auto a = admit("c" + std::to_string(c.conn), ip); !a) return fail(a.error());
  auto req = prepare(cmd, "conn:" + std::to_string(c.conn));
  if (!req) return fail(req.error());

  if (auto old = inflight_.find(c.conn); old != inflight_.end()) { engine_.cancel(old->second); inflight_.erase(old); }  // newest wins
  std::string fen = req.value().fen;
  ConnectionId conn = c.conn;
  std::string reqId = c.reqId;
  JobId id = engine_.submit(std::move(req.value()), [this, conn, reqId, fen](Result<SearchResult> res) {
    inflight_.erase(conn);
    if (!res) { events_.send(conn, proto::errorMessage(reqId, res.error())); return; }
    events_.send(conn, proto::envelope("analysis.result", reqId, proto::analysisResultJson(fen, res.value())));
  });
  inflight_[c.conn] = id;
}

void AnalysisService::cancel(const Ctx& c) {
  auto it = inflight_.find(c.conn);
  if (it == inflight_.end()) return;
  engine_.cancel(it->second);
  inflight_.erase(it);
  events_.send(c.conn, proto::envelope("analysis.cancelled", c.reqId, Json::object()));
}

JobId AnalysisService::requestDetached(const std::string& ip, const AnalysisCmd& cmd, Detached done) {
  if (auto a = admit("", ip); !a) { done(a.error()); return 0; }
  auto req = prepare(cmd, "ip:" + ip);
  if (!req) { done(req.error()); return 0; }
  std::string fen = req.value().fen;
  return engine_.submit(std::move(req.value()), [done = std::move(done), fen](Result<SearchResult> res) {
    if (!res) { done(res.error()); return; }
    done(proto::analysisResultJson(fen, res.value()));
  });
}

}  // namespace kc
