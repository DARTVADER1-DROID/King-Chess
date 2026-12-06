#include "application/protocol_handler.hpp"

#include "application/protocol_json.hpp"

namespace kc {

ProtocolHandler::ProtocolHandler(IClock& clock, IEventPublisher& events, RoomService& rooms, AnalysisService* analysis,
                                 IEngineGateway* engine, ProtocolLimits limits, Metrics* metrics)
    : clock_(clock), events_(events), rooms_(rooms), analysis_(analysis), engine_(engine), limits_(limits), metrics_(metrics) {}

void ProtocolHandler::onConnected(ConnectionId conn, const std::string& ip) {
  conns_.emplace(conn, Conn{TokenBucket(limits_.burst, limits_.ratePerSec), 0});
  rooms_.onConnected(conn, ip);
  if (analysis_) analysis_->onConnected(conn, ip);
  sendReady(conn, "");
}

void ProtocolHandler::onDisconnected(ConnectionId conn) {
  rooms_.onDisconnected(conn);
  if (analysis_) analysis_->onDisconnected(conn);
  conns_.erase(conn);
}

void ProtocolHandler::sendReady(ConnectionId conn, const std::string& reqId) {
  Json p = Json::object();
  p["sessionId"] = "c" + std::to_string(conn);
  p["protocol"] = proto::kVersion;
  Json lim = Json::object();
  lim["maxFrameBytes"] = limits_.maxFrameBytes;
  p["limits"] = std::move(lim);
  p["serverTimeMs"] = clock_.unixMs();
  Json e = Json::object();
  e["available"] = engine_ && engine_->healthy();
  e["version"] = engine_ ? Json(engine_->version()) : Json();
  p["engine"] = std::move(e);
  events_.send(conn, proto::envelope("session.ready", reqId, std::move(p)));
}

void ProtocolHandler::strike(ConnectionId conn, const char* why) {
  auto it = conns_.find(conn);
  if (it == conns_.end()) return;
  if (metrics_) metrics_->inc(std::string("kc_protocol_violations_total{kind=\"") + why + "\"}");
  if (++it->second.strikes > limits_.maxStrikes) events_.close(conn, 1008, "too many protocol violations");
}

void ProtocolHandler::onMessage(ConnectionId conn, std::string_view text) {
  auto it = conns_.find(conn);
  if (it == conns_.end()) return;
  if (metrics_) metrics_->inc("kc_messages_total");
  int64_t now = clock_.nowMs();
  if (!it->second.bucket.allow(now)) {
    int64_t retry = it->second.bucket.retryAfterMs(now);
    events_.send(conn, proto::errorMessage("", makeError("RATE_LIMITED", "slow down", static_cast<int>(retry))));
    strike(conn, "rate");
    return;
  }
  if (text.size() > static_cast<size_t>(limits_.maxFrameBytes)) {
    events_.send(conn, proto::errorMessage("", makeError("INVALID_MESSAGE", "message too large")));
    strike(conn, "size");
    return;
  }
  std::string reqId;
  auto parsed = parseClientMessage(text, &reqId);
  if (!parsed) {
    events_.send(conn, proto::errorMessage(reqId, parsed.error()));
    strike(conn, "invalid");
    return;
  }
  if (it->second.strikes > 0) --it->second.strikes;  // good behaviour heals
  route(conn, parsed.value());
}

namespace {
template <class... Ts> struct Overloaded : Ts... { using Ts::operator()...; };
template <class... Ts> Overloaded(Ts...) -> Overloaded<Ts...>;
}  // namespace

void ProtocolHandler::route(ConnectionId conn, const ParsedMessage& m) {
  Ctx c{conn, m.reqId};
  std::visit(Overloaded{
                 [&](const HelloCmd&) { sendReady(conn, m.reqId); },
                 [&](const PingCmd&) { events_.send(conn, proto::envelope("pong", m.reqId, Json::object())); },
                 [&](const CreateGameCmd& x) { rooms_.createGame(c, x); },
                 [&](const JoinGameCmd& x) { rooms_.joinGame(c, x); },
                 [&](const ResumeCmd& x) { rooms_.resumeGame(c, x); },
                 [&](const MoveCmd& x) { rooms_.move(c, x); },
                 [&](const ResignCmd&) { rooms_.resign(c); },
                 [&](const OfferDrawCmd&) { rooms_.offerDraw(c); },
                 [&](const RespondDrawCmd& x) { rooms_.respondDraw(c, x.accept); },
                 [&](const ClaimDrawCmd&) { rooms_.claimDraw(c); },
                 [&](const OfferRematchCmd&) { rooms_.offerRematch(c); },
                 [&](const RespondRematchCmd& x) { rooms_.respondRematch(c, x.accept); },
                 [&](const TakebackCmd&) { rooms_.takeback(c); },
                 [&](const LeaveCmd&) { rooms_.leave(c); },
                 [&](const EngineRetryCmd&) { rooms_.engineRetry(c); },
                 [&](const AnalysisCmd& x) {
                   if (!analysis_) { events_.send(conn, proto::errorMessage(m.reqId, makeError("ENGINE_UNAVAILABLE", "analysis is not available"))); return; }
                   analysis_->request(c, x);
                 },
                 [&](const AnalysisCancelCmd&) { if (analysis_) analysis_->cancel(c); },
             },
             m.cmd);
}

void ProtocolHandler::announceShutdown() {
  for (auto& [conn, st] : conns_) events_.send(conn, proto::envelope("server.shutting_down", "", Json::object()));
}

}  // namespace kc
