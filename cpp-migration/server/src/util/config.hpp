#pragma once
// One typed configuration object, built from KC_* environment variables and validated at startup.
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "util/log.hpp"
#include "util/result.hpp"

namespace kc {

struct Config {
  // network
  std::string host = "0.0.0.0";
  int port = 3001;
  std::vector<std::string> allowedOrigins = {"http://localhost:5173"};
  bool allowNoOrigin = true;
  int maxConnections = 10000;
  int maxConnectionsPerIp = 50;
  int maxFrameBytes = 4096;
  int wsPingIntervalMs = 20000;
  double msgRatePerSec = 20;
  double msgBurst = 40;
  int outboundQueueMaxBytes = 262144;
  int shutdownDrainMs = 10000;
  int trustProxyHops = 0;
  int httpIdleMs = 10000;
  // engine
  std::string enginePath = "stockfish";
  int enginePoolSize = 2;
  int engineHashMb = 16;
  int engineThreads = 1;
  int engineQueueMax = 64;
  int engineMoveWaitMs = 5000;
  int engineAnalysisWaitMs = 2000;
  int engineStartupTimeoutMs = 5000;
  int engineStopGraceMs = 2000;
  int engineOwnerMaxJobs = 2;
  int analysisMaxMs = 15000;
  int64_t analysisNodesCap = 0;
  int cacheEntries = 2048;
  int cacheTtlMs = 600000;
  // rooms
  int graceMs = 60000;
  int finishedTtlMs = 600000;
  int waitingTtlMs = 900000;
  int maxRooms = 5000;
  int maxOpenRoomsPerIp = 5;
  int drawCooldownMs = 30000;
  int maxDrawOffers = 3;
  int sweepIntervalMs = 5000;
  // abuse limits
  int analysisPerSessionPerMin = 10;
  int analysisPerIpPerMin = 30;
  bool httpAnalysisEnabled = false;
  bool accountsEnabled = false;
  int passwordIterations = 600000;
  int hashThreads = 2;
  int hashQueueMax = 32;
  bool cookieSecure = true;
  std::string cookieSameSite = "Lax";
  LogLevel logLevel = LogLevel::Info;

  // Parses and validates. All problems are reported together.
  static Result<Config> fromEnv(const std::map<std::string, std::string>& env);
};

}  // namespace kc
