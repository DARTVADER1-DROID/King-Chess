// Composition root: the only place that names concrete types and wires the layers together.
#include <arpa/inet.h>
#include <netinet/in.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/signalfd.h>
#include <unistd.h>

#include <cstdlib>
#include <cstring>
#include <iostream>
#include <map>
#include <memory>

#include "application/analysis_service.hpp"
#include "application/protocol_handler.hpp"
#include "application/room_service.hpp"
#include "infrastructure/engine_pool.hpp"
#include "infrastructure/epoll_loop.hpp"
#include "infrastructure/memory_account_store.hpp"
#include "infrastructure/pbkdf2_hasher.hpp"
#include "infrastructure/thread_pool.hpp"
#include "application/account_service.hpp"
#include "transport/account_routes.hpp"
#include "transport/http_routes.hpp"
#include "transport/server.hpp"
#include "util/clock.hpp"
#include "util/config.hpp"
#include "util/log.hpp"

extern char** environ;

using namespace kc;

// `king-chess-server --healthcheck`: used by the container HEALTHCHECK (no curl in the image).
static int healthcheck() {
  const char* portEnv = std::getenv("KC_PORT");
  int port = portEnv ? std::atoi(portEnv) : 3001;
  int fd = ::socket(AF_INET, SOCK_STREAM, 0);
  if (fd < 0) return 1;
  timeval tv{2, 0};
  setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
  setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_port = htons(static_cast<uint16_t>(port));
  inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
  if (::connect(fd, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0) { ::close(fd); return 1; }
  const char* req = "GET /api/health/live HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n";
  if (::send(fd, req, std::strlen(req), 0) < 0) { ::close(fd); return 1; }
  char buf[256] = {0};
  ssize_t n = ::recv(fd, buf, sizeof buf - 1, 0);
  ::close(fd);
  return n > 0 && std::strstr(buf, " 200 ") != nullptr ? 0 : 1;
}

int main(int argc, char** argv) {
  if (argc > 1 && std::strcmp(argv[1], "--healthcheck") == 0) return healthcheck();
  std::map<std::string, std::string> env;
  for (char** e = environ; e && *e; ++e) {
    std::string kv = *e;
    size_t eq = kv.find('=');
    if (eq != std::string::npos && kv.rfind("KC_", 0) == 0) env[kv.substr(0, eq)] = kv.substr(eq + 1);
  }
  auto cfgr = Config::fromEnv(env);
  if (!cfgr) {
    std::cerr << "invalid configuration: " << cfgr.error().message << "\n";
    return 1;
  }
  const Config cfg = cfgr.value();
  Log::setLevel(cfg.logLevel);

  sigset_t mask;
  sigemptyset(&mask);
  sigaddset(&mask, SIGINT);
  sigaddset(&mask, SIGTERM);
  sigprocmask(SIG_BLOCK, &mask, nullptr);
  signal(SIGPIPE, SIG_IGN);

  EpollLoop loop;
  SystemClock clock;
  SystemRandom random;
  Metrics metrics;

  EnginePoolOptions eo;
  eo.session.path = cfg.enginePath;
  eo.session.hashMb = cfg.engineHashMb;
  eo.session.threads = cfg.engineThreads;
  eo.session.startupTimeoutMs = cfg.engineStartupTimeoutMs;
  eo.session.stopGraceMs = cfg.engineStopGraceMs;
  eo.poolSize = cfg.enginePoolSize;
  eo.queueMax = cfg.engineQueueMax;
  eo.moveWaitMs = cfg.engineMoveWaitMs;
  eo.analysisWaitMs = cfg.engineAnalysisWaitMs;
  eo.ownerMaxJobs = cfg.engineOwnerMaxJobs;
  eo.cacheEntries = cfg.cacheEntries;
  eo.cacheTtlMs = cfg.cacheTtlMs;
  EnginePool pool(loop, eo, &metrics);
  pool.start();

  RoomLimits rl;
  rl.graceMs = cfg.graceMs;
  rl.finishedTtlMs = cfg.finishedTtlMs;
  rl.waitingTtlMs = cfg.waitingTtlMs;
  rl.maxRooms = cfg.maxRooms;
  rl.maxOpenRoomsPerIp = cfg.maxOpenRoomsPerIp;
  rl.drawCooldownMs = cfg.drawCooldownMs;
  rl.maxDrawOffers = cfg.maxDrawOffers;

  // The server is created after the services but they need it as publisher: break the cycle with a forwarder.
  struct Forwarder final : IEventPublisher {
    IEventPublisher* target = nullptr;
    void send(ConnectionId to, const Json& m) override { if (target) target->send(to, m); }
    void close(ConnectionId c, int code, const std::string& r) override { if (target) target->close(c, code, r); }
  } publisher;

  RoomService rooms(RoomServiceDeps{clock, loop, publisher, random, &pool, &metrics}, rl);
  AnalysisLimits al;
  al.maxMs = cfg.analysisMaxMs;
  al.nodesCap = cfg.analysisNodesCap;
  al.perSessionPerMin = cfg.analysisPerSessionPerMin;
  al.perIpPerMin = cfg.analysisPerIpPerMin;
  AnalysisService analysis(clock, pool, rooms, publisher, al, &metrics);
  ProtocolLimits pl;
  pl.ratePerSec = cfg.msgRatePerSec;
  pl.burst = cfg.msgBurst;
  pl.maxFrameBytes = cfg.maxFrameBytes;
  ProtocolHandler handler(clock, publisher, rooms, &analysis, &pool, pl, &metrics);

  ServerOptions so;
  so.host = cfg.host;
  so.port = cfg.port;
  so.allowedOrigins = cfg.allowedOrigins;
  so.allowNoOrigin = cfg.allowNoOrigin;
  so.maxConnections = cfg.maxConnections;
  so.maxConnectionsPerIp = cfg.maxConnectionsPerIp;
  so.maxFrameBytes = cfg.maxFrameBytes;
  so.pingIntervalMs = cfg.wsPingIntervalMs;
  so.outboundQueueMaxBytes = cfg.outboundQueueMaxBytes;
  so.trustProxyHops = cfg.trustProxyHops;
  so.httpIdleMs = cfg.httpIdleMs;
  WsCallbacks cb;
  cb.onOpen = [&](ConnectionId id, const std::string& ip) { handler.onConnected(id, ip); };
  cb.onMessage = [&](ConnectionId id, std::string_view text) { handler.onMessage(id, text); };
  cb.onClose = [&](ConnectionId id) { handler.onDisconnected(id); };
  HttpWsServer server(loop, so, cb, &metrics);
  publisher.target = &server;

  registerHealthRoutes(server, &pool, &metrics);
  if (cfg.httpAnalysisEnabled) registerAnalysisRoute(server, analysis);

  // Accounts are optional and off by default. The in-memory adapters are for development: persistent
  // PostgreSQL adapters implement the same ports (see server/migrations and docs/IMPLEMENTATION_STATUS.md).
  std::unique_ptr<MemoryPlayerRepository> playerRepo;
  std::unique_ptr<MemorySessionStore> sessionStore;
  std::unique_ptr<Pbkdf2Hasher> hasher;
  std::unique_ptr<ThreadPool> hashPool;
  std::unique_ptr<AccountService> accounts;
  if (cfg.accountsEnabled) {
    playerRepo = std::make_unique<MemoryPlayerRepository>();
    sessionStore = std::make_unique<MemorySessionStore>();
    hasher = std::make_unique<Pbkdf2Hasher>(static_cast<uint32_t>(cfg.passwordIterations));
    hashPool = std::make_unique<ThreadPool>(static_cast<size_t>(cfg.hashThreads), static_cast<size_t>(cfg.hashQueueMax));
    accounts = std::make_unique<AccountService>(clock, random, *playerRepo, *sessionStore, *hasher, *hashPool, loop);
    AccountRouteOptions ao;
    ao.allowedOrigins = cfg.allowedOrigins;
    ao.cookieSecure = cfg.cookieSecure;
    ao.sameSite = cfg.cookieSameSite;
    registerAccountRoutes(server, *accounts, ao);
  }

  if (auto st = server.listen(); !st) {
    Log::error("cannot listen", {{"error", st.error().message}, {"port", cfg.port}});
    pool.shutdown();
    return 2;
  }
  Log::info("king-chess server listening", {{"host", cfg.host}, {"port", server.boundPort()}, {"engine", cfg.enginePath}});

  // periodic housekeeping
  std::function<void()> tick = [&] {
    rooms.sweep();
    if (accounts) accounts->purgeExpired();
    metrics.set("kc_engine_healthy", pool.healthy() ? 1 : 0);
    loop.setTimer(cfg.sweepIntervalMs, tick);
  };
  loop.setTimer(cfg.sweepIntervalMs, tick);

  // graceful shutdown on SIGTERM / SIGINT (closes OPS-02)
  int sfd = signalfd(-1, &mask, SFD_NONBLOCK | SFD_CLOEXEC);
  bool draining = false;
  loop.watchFd(sfd, kFdRead, [&](uint32_t) {
    signalfd_siginfo si;
    while (read(sfd, &si, sizeof si) == static_cast<ssize_t>(sizeof si)) {}
    if (draining) { Log::warn("second signal: stopping now"); loop.stop(); return; }
    draining = true;
    Log::info("shutdown requested; draining", {{"drainMs", cfg.shutdownDrainMs}});
    server.stopAccepting();
    handler.announceShutdown();
    rooms.shutdown();
    loop.setTimer(cfg.shutdownDrainMs, [&] {
      server.closeAll(1001, "server shutting down");
      pool.shutdown();
      loop.setTimer(300, [&] { loop.stop(); });  // let close frames flush
    });
  });

  loop.run();
  Log::info("bye");
  return 0;
}
