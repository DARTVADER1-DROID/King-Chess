#pragma once
// HTTP/1.1 + WebSocket server on the application's IIoLoop abstraction.
// Implements IEventPublisher so the application can push events to connections.
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <unordered_map>

#include "application/ports.hpp"
#include "transport/http.hpp"
#include "transport/ws_frame.hpp"
#include "util/metrics.hpp"
#include "util/result.hpp"

namespace kc {

struct ServerOptions {
  std::string host = "0.0.0.0";
  int port = 3001;
  std::vector<std::string> allowedOrigins;
  bool allowNoOrigin = true;
  int maxConnections = 10000;
  int maxConnectionsPerIp = 50;
  int maxFrameBytes = 4096;
  int pingIntervalMs = 20000;
  int outboundQueueMaxBytes = 262144;
  int trustProxyHops = 0;  // number of trusted reverse proxies in front (X-Forwarded-For)
  size_t maxHttpHead = 8192;
  size_t maxHttpBody = 16384;
  int httpIdleMs = 10000;
};

struct WsCallbacks {
  std::function<void(ConnectionId, const std::string& ip)> onOpen;
  std::function<void(ConnectionId, std::string_view text)> onMessage;
  std::function<void(ConnectionId)> onClose;
};

class HttpWsServer;

// Handle used to answer a request, possibly later (asynchronously).
class HttpResponder {
 public:
  void reply(HttpResponse r) const;
  void onClientClose(std::function<void()> cb) const;  // fires if the client goes away before reply()

 private:
  friend class HttpWsServer;
  std::shared_ptr<bool> alive_;
  HttpWsServer* server_ = nullptr;
  ConnectionId conn_ = 0;
  uint64_t seq_ = 0;
  std::string origin_;
  bool keepAlive_ = true;
};

using HttpHandler = std::function<void(const HttpRequest&, const std::string& clientIp, HttpResponder)>;

class HttpWsServer final : public IEventPublisher {
 public:
  HttpWsServer(IIoLoop& loop, ServerOptions opts, WsCallbacks cb, Metrics* metrics = nullptr);
  ~HttpWsServer() override;

  Status listen();
  int boundPort() const { return boundPort_; }
  void route(const std::string& method, const std::string& path, HttpHandler h);

  void send(ConnectionId to, const Json& message) override;
  void close(ConnectionId conn, int code, const std::string& reason) override;

  void stopAccepting();
  void closeAll(int code, const std::string& reason);
  size_t connectionCount() const { return conns_.size(); }

 private:
  friend class HttpResponder;
  struct Conn {
    ConnectionId id = 0;
    int fd = -1;
    std::string peerIp;
    std::string ip;  // effective client address
    bool ws = false;
    bool closing = false;
    bool shutdownSent = false;  // lingering close: FIN sent, waiting for the peer to finish
    bool dead = false;
    bool pendingAsync = false;
    bool keepAliveAfter = true;
    uint64_t seq = 0;
    std::string rx;
    std::deque<std::string> txq;
    size_t txOffset = 0;
    size_t txBytes = 0;
    bool writeWatched = false;
    int64_t lastRx = 0;
    int64_t lastPing = 0;
    int64_t openedAt = 0;
    int64_t closingSince = 0;
    std::unique_ptr<WsParser> parser;
    std::vector<std::function<void()>> closeCbs;
  };

  void onAccept();
  void onConnEvent(ConnectionId id, uint32_t events);
  void readable(Conn& c);
  void processHttp(Conn& c);
  void dispatchHttp(Conn& c, HttpRequest& req);
  void handshake(Conn& c, const HttpRequest& req);
  void processWs(Conn& c);
  void queue(Conn& c, std::string data);
  void flush(Conn& c);
  void sendHttp(Conn& c, HttpResponse r, bool keepAlive, const std::string& origin);
  void finishRequest(Conn& c, bool keepAlive);
  void markClosing(Conn& c);
  void finishClosing(Conn& c);
  void scheduleDestroy(ConnectionId id);
  void destroyNow(ConnectionId id);
  void sweep();
  bool originAllowed(const std::string& origin) const;
  std::string effectiveIp(const Conn& c, const HttpRequest& req) const;
  void addCors(HttpResponse& r, const std::string& origin) const;
  Conn* find(ConnectionId id);

  IIoLoop& loop_;
  ServerOptions opts_;
  WsCallbacks cb_;
  Metrics* metrics_;
  int listenFd_ = -1;
  int boundPort_ = 0;
  TimerId sweepTimer_ = 0;
  ConnectionId nextId_ = 1;
  bool accepting_ = false;
  std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
  std::unordered_map<ConnectionId, std::unique_ptr<Conn>> conns_;
  std::map<std::pair<std::string, std::string>, HttpHandler> routes_;
  std::unordered_map<std::string, int> wsPerIp_;
};

}  // namespace kc
