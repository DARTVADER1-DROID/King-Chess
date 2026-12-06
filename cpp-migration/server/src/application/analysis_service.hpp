#pragma once
// Position analysis for players and for the compatibility HTTP endpoint.
// Enforces: session lock while in a live online game (SEC-10), rate limits (SEC-01),
// validated and normalised FEN (no raw client text reaches the engine), per-request cancellation.
#include <functional>
#include <unordered_map>

#include "application/commands.hpp"
#include "application/engine_port.hpp"
#include "application/ports.hpp"
#include "application/room_service.hpp"
#include "util/clock.hpp"
#include "util/metrics.hpp"
#include "util/rate_limiter.hpp"

namespace kc {

struct AnalysisLimits {
  int defaultDepth = 16;
  int maxDepth = 22;
  int maxMultiPv = 3;
  int maxMs = 15000;           // soft deadline for every analysis search
  int64_t nodesCap = 0;        // 0 = none
  int perSessionPerMin = 10;
  int perIpPerMin = 30;
};

class AnalysisService {
 public:
  using Detached = std::function<void(Result<Json>)>;

  AnalysisService(IClock& clock, IEngineGateway& engine, IEngineAccessPolicy& policy, IEventPublisher& events,
                  AnalysisLimits limits, Metrics* metrics = nullptr);

  void onConnected(ConnectionId conn, const std::string& ip);
  void onDisconnected(ConnectionId conn);

  void request(const Ctx& c, const AnalysisCmd& cmd);  // WebSocket path, result via analysis.result
  void cancel(const Ctx& c);

  // HTTP compatibility path: no session, IP limits only. Returns the job id for cancellation.
  JobId requestDetached(const std::string& ip, const AnalysisCmd& cmd, Detached done);
  void cancelDetached(JobId id) { engine_.cancel(id); }

 private:
  Result<SearchRequest> prepare(const AnalysisCmd& cmd, const std::string& owner);
  Status admit(const std::string& sessionKey, const std::string& ip);

  IClock& clock_;
  IEngineGateway& engine_;
  IEngineAccessPolicy& policy_;
  IEventPublisher& events_;
  AnalysisLimits limits_;
  Metrics* metrics_;
  KeyedRateLimiter perSession_;
  KeyedRateLimiter perIp_;
  std::unordered_map<ConnectionId, std::string> ip_;
  std::unordered_map<ConnectionId, JobId> inflight_;
};

}  // namespace kc
