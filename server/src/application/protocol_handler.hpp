#pragma once
// Bridges the transport and the services: parse, rate limit per connection, route commands.
#include <unordered_map>

#include "application/analysis_service.hpp"
#include "application/protocol_parser.hpp"
#include "application/room_service.hpp"
#include "util/rate_limiter.hpp"

namespace kc {

struct ProtocolLimits {
  double ratePerSec = 20;
  double burst = 40;
  int maxStrikes = 20;
  int maxFrameBytes = 4096;
};

class ProtocolHandler {
 public:
  ProtocolHandler(IClock& clock, IEventPublisher& events, RoomService& rooms, AnalysisService* analysis,
                  IEngineGateway* engine, ProtocolLimits limits, Metrics* metrics = nullptr);

  void onConnected(ConnectionId conn, const std::string& ip);
  void onMessage(ConnectionId conn, std::string_view text);
  void onDisconnected(ConnectionId conn);
  void announceShutdown();  // broadcast server.shutting_down

 private:
  struct Conn { TokenBucket bucket; int strikes = 0; };
  void route(ConnectionId conn, const ParsedMessage& m);
  void sendReady(ConnectionId conn, const std::string& reqId);
  void strike(ConnectionId conn, const char* why);

  IClock& clock_;
  IEventPublisher& events_;
  RoomService& rooms_;
  AnalysisService* analysis_;
  IEngineGateway* engine_;
  ProtocolLimits limits_;
  Metrics* metrics_;
  std::unordered_map<ConnectionId, Conn> conns_;
};

}  // namespace kc
