#include "util/config.hpp"

#include <charconv>

namespace kc {
namespace {

struct Reader {
  const std::map<std::string, std::string>& env;
  std::string problems;

  void bad(const std::string& k, const std::string& why) { problems += k + ": " + why + "; "; }

  void str(const char* k, std::string& out) {
    auto it = env.find(k);
    if (it != env.end() && !it->second.empty()) out = it->second;
  }
  void integer(const char* k, int& out, int lo, int hi) {
    auto it = env.find(k);
    if (it == env.end() || it->second.empty()) return;
    long long v = 0;
    auto r = std::from_chars(it->second.data(), it->second.data() + it->second.size(), v);
    if (r.ec != std::errc() || r.ptr != it->second.data() + it->second.size()) { bad(k, "not an integer"); return; }
    if (v < lo || v > hi) { bad(k, "must be between " + std::to_string(lo) + " and " + std::to_string(hi)); return; }
    out = static_cast<int>(v);
  }
  void integer64(const char* k, int64_t& out, int64_t lo, int64_t hi) {
    auto it = env.find(k);
    if (it == env.end() || it->second.empty()) return;
    long long v = 0;
    auto r = std::from_chars(it->second.data(), it->second.data() + it->second.size(), v);
    if (r.ec != std::errc() || r.ptr != it->second.data() + it->second.size() || v < lo || v > hi) { bad(k, "invalid integer"); return; }
    out = v;
  }
  void real(const char* k, double& out, double lo, double hi) {
    auto it = env.find(k);
    if (it == env.end() || it->second.empty()) return;
    char* end = nullptr;
    double v = std::strtod(it->second.c_str(), &end);
    if (end == it->second.c_str() || *end != '\0' || v < lo || v > hi) { bad(k, "invalid number"); return; }
    out = v;
  }
  void boolean(const char* k, bool& out) {
    auto it = env.find(k);
    if (it == env.end() || it->second.empty()) return;
    if (it->second == "1" || it->second == "true") out = true;
    else if (it->second == "0" || it->second == "false") out = false;
    else bad(k, "must be true/false/1/0");
  }
};

std::vector<std::string> splitCsv(const std::string& s) {
  std::vector<std::string> out;
  size_t i = 0;
  while (i <= s.size()) {
    size_t j = s.find(',', i);
    if (j == std::string::npos) j = s.size();
    std::string part = s.substr(i, j - i);
    size_t a = part.find_first_not_of(" \t"), b = part.find_last_not_of(" \t");
    if (a != std::string::npos) out.push_back(part.substr(a, b - a + 1));
    i = j + 1;
  }
  return out;
}

}  // namespace

Result<Config> Config::fromEnv(const std::map<std::string, std::string>& env) {
  Config c;
  Reader r{env, {}};
  r.str("KC_HOST", c.host);
  r.integer("KC_PORT", c.port, 1, 65535);
  if (auto it = env.find("KC_ALLOWED_ORIGINS"); it != env.end() && !it->second.empty()) c.allowedOrigins = splitCsv(it->second);
  for (const auto& o : c.allowedOrigins)
    if (o.rfind("http://", 0) != 0 && o.rfind("https://", 0) != 0) r.bad("KC_ALLOWED_ORIGINS", "origins must start with http:// or https://");
  r.boolean("KC_ALLOW_NO_ORIGIN", c.allowNoOrigin);
  r.integer("KC_MAX_CONNECTIONS", c.maxConnections, 1, 1000000);
  r.integer("KC_MAX_CONNECTIONS_PER_IP", c.maxConnectionsPerIp, 1, 100000);
  r.integer("KC_MAX_FRAME_BYTES", c.maxFrameBytes, 256, 1 << 20);
  r.integer("KC_WS_PING_INTERVAL_MS", c.wsPingIntervalMs, 1000, 600000);
  r.real("KC_MSG_RATE_PER_SEC", c.msgRatePerSec, 0.1, 10000);
  r.real("KC_MSG_BURST", c.msgBurst, 1, 100000);
  r.integer("KC_OUTBOUND_QUEUE_MAX_BYTES", c.outboundQueueMaxBytes, 4096, 1 << 26);
  r.integer("KC_HTTP_IDLE_MS", c.httpIdleMs, 200, 600000);
  r.integer("KC_TRUST_PROXY_HOPS", c.trustProxyHops, 0, 5);
  r.integer("KC_SHUTDOWN_DRAIN_MS", c.shutdownDrainMs, 0, 300000);
  r.str("KC_ENGINE_PATH", c.enginePath);
  r.integer("KC_ENGINE_POOL_SIZE", c.enginePoolSize, 1, 64);
  r.integer("KC_ENGINE_HASH_MB", c.engineHashMb, 1, 65536);
  r.integer("KC_ENGINE_THREADS", c.engineThreads, 1, 256);
  r.integer("KC_ENGINE_QUEUE_MAX", c.engineQueueMax, 1, 100000);
  r.integer("KC_ENGINE_MOVE_WAIT_MS", c.engineMoveWaitMs, 1, 600000);
  r.integer("KC_ENGINE_ANALYSIS_WAIT_MS", c.engineAnalysisWaitMs, 1, 600000);
  r.integer("KC_ENGINE_STARTUP_TIMEOUT_MS", c.engineStartupTimeoutMs, 100, 600000);
  r.integer("KC_ENGINE_STOP_GRACE_MS", c.engineStopGraceMs, 10, 60000);
  r.integer("KC_ENGINE_OWNER_MAX_JOBS", c.engineOwnerMaxJobs, 1, 100);
  r.integer("KC_ANALYSIS_MAX_MS", c.analysisMaxMs, 100, 600000);
  r.integer64("KC_ANALYSIS_NODES_CAP", c.analysisNodesCap, 0, INT64_C(1) << 50);
  r.integer("KC_CACHE_ENTRIES", c.cacheEntries, 0, 10000000);
  r.integer("KC_CACHE_TTL_MS", c.cacheTtlMs, 1000, 86400000);
  r.integer("KC_GRACE_MS", c.graceMs, 0, 3600000);
  r.integer("KC_FINISHED_TTL_MS", c.finishedTtlMs, 0, 86400000);
  r.integer("KC_WAITING_TTL_MS", c.waitingTtlMs, 1000, 86400000);
  r.integer("KC_MAX_ROOMS", c.maxRooms, 1, 10000000);
  r.integer("KC_MAX_OPEN_ROOMS_PER_IP", c.maxOpenRoomsPerIp, 1, 10000);
  r.integer("KC_DRAW_COOLDOWN_MS", c.drawCooldownMs, 0, 3600000);
  r.integer("KC_MAX_DRAW_OFFERS", c.maxDrawOffers, 1, 100);
  r.integer("KC_SWEEP_INTERVAL_MS", c.sweepIntervalMs, 100, 600000);
  r.integer("KC_ANALYSIS_PER_SESSION_PER_MIN", c.analysisPerSessionPerMin, 1, 100000);
  r.integer("KC_ANALYSIS_PER_IP_PER_MIN", c.analysisPerIpPerMin, 1, 100000);
  r.boolean("KC_HTTP_ANALYSIS", c.httpAnalysisEnabled);
  r.boolean("KC_ACCOUNTS_ENABLED", c.accountsEnabled);
  r.integer("KC_PASSWORD_ITERATIONS", c.passwordIterations, 1000, 100000000);
  r.integer("KC_HASH_THREADS", c.hashThreads, 1, 64);
  r.integer("KC_HASH_QUEUE_MAX", c.hashQueueMax, 1, 10000);
  r.boolean("KC_COOKIE_SECURE", c.cookieSecure);
  r.str("KC_COOKIE_SAMESITE", c.cookieSameSite);
  if (c.cookieSameSite != "Lax" && c.cookieSameSite != "Strict" && c.cookieSameSite != "None") r.bad("KC_COOKIE_SAMESITE", "must be Lax, Strict or None");
  if (c.cookieSameSite == "None" && !c.cookieSecure) r.bad("KC_COOKIE_SAMESITE", "None requires KC_COOKIE_SECURE=true");
  if (auto it = env.find("KC_LOG_LEVEL"); it != env.end() && !it->second.empty()) {
    if (!Log::parseLevel(it->second, c.logLevel)) r.bad("KC_LOG_LEVEL", "must be debug, info, warn, error or off");
  }
  if (!r.problems.empty()) return makeError("CONFIG_INVALID", r.problems);
  return c;
}

}  // namespace kc
