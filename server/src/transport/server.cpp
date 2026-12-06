#include "transport/server.hpp"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>

#include "util/crypto.hpp"
#include "util/log.hpp"

namespace kc {
namespace {
const char* kWsGuid = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";

bool containsToken(const std::string& headerValue, const char* token) {
  std::string v = toLower(headerValue);
  size_t pos = 0;
  while (pos <= v.size()) {
    size_t e = v.find(',', pos);
    if (e == std::string::npos) e = v.size();
    std::string part = v.substr(pos, e - pos);
    size_t a = part.find_first_not_of(' '), b = part.find_last_not_of(' ');
    if (a != std::string::npos && part.substr(a, b - a + 1) == token) return true;
    pos = e + 1;
  }
  return false;
}

HttpResponse jsonError(int status, const char* code, const char* msg) {
  HttpResponse r;
  r.status = status;
  Json j = Json::object();
  j["code"] = code;
  j["message"] = msg;
  r.body = j.dump();
  return r;
}
}  // namespace

// ---------- responder ----------

void HttpResponder::reply(HttpResponse r) const {
  if (!alive_ || !*alive_) return;
  auto it = server_->conns_.find(conn_);
  if (it == server_->conns_.end()) return;
  HttpWsServer::Conn& c = *it->second;
  if (c.dead || c.seq != seq_ || !c.pendingAsync) return;
  server_->sendHttp(c, std::move(r), keepAlive_, origin_);
  server_->finishRequest(c, keepAlive_);
}

void HttpResponder::onClientClose(std::function<void()> cb) const {
  if (!alive_ || !*alive_) return;
  auto it = server_->conns_.find(conn_);
  if (it == server_->conns_.end()) return;
  it->second->closeCbs.push_back(std::move(cb));  // cleared when the request is answered
}

// ---------- lifecycle ----------

HttpWsServer::HttpWsServer(IIoLoop& loop, ServerOptions opts, WsCallbacks cb, Metrics* metrics)
    : loop_(loop), opts_(std::move(opts)), cb_(std::move(cb)), metrics_(metrics) {}

HttpWsServer::~HttpWsServer() {
  *alive_ = false;
  if (sweepTimer_) loop_.cancelTimer(sweepTimer_);
  if (listenFd_ >= 0) { loop_.unwatchFd(listenFd_); ::close(listenFd_); }
  for (auto& [id, c] : conns_) {
    loop_.unwatchFd(c->fd);
    ::close(c->fd);
  }
  conns_.clear();
}

void HttpWsServer::route(const std::string& method, const std::string& path, HttpHandler h) { routes_[{method, path}] = std::move(h); }

Status HttpWsServer::listen() {
  bool v6 = opts_.host.find(':') != std::string::npos;
  int fd = ::socket(v6 ? AF_INET6 : AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
  if (fd < 0) return makeError("LISTEN_FAILED", std::string("socket: ") + std::strerror(errno));
  int one = 1;
  setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
  if (v6) {
    int off = 0;
    setsockopt(fd, IPPROTO_IPV6, IPV6_V6ONLY, &off, sizeof off);
    sockaddr_in6 a{};
    a.sin6_family = AF_INET6;
    a.sin6_port = htons(static_cast<uint16_t>(opts_.port));
    if (inet_pton(AF_INET6, opts_.host.c_str(), &a.sin6_addr) != 1) { ::close(fd); return makeError("LISTEN_FAILED", "bad host address"); }
    if (::bind(fd, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0) { int e = errno; ::close(fd); return makeError("LISTEN_FAILED", std::string("bind: ") + std::strerror(e)); }
  } else {
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(static_cast<uint16_t>(opts_.port));
    if (inet_pton(AF_INET, opts_.host.c_str(), &a.sin_addr) != 1) { ::close(fd); return makeError("LISTEN_FAILED", "bad host address"); }
    if (::bind(fd, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0) { int e = errno; ::close(fd); return makeError("LISTEN_FAILED", std::string("bind: ") + std::strerror(e)); }
  }
  if (::listen(fd, 512) != 0) { int e = errno; ::close(fd); return makeError("LISTEN_FAILED", std::string("listen: ") + std::strerror(e)); }
  sockaddr_storage ss{};
  socklen_t sl = sizeof ss;
  getsockname(fd, reinterpret_cast<sockaddr*>(&ss), &sl);
  boundPort_ = ntohs(ss.ss_family == AF_INET6 ? reinterpret_cast<sockaddr_in6*>(&ss)->sin6_port : reinterpret_cast<sockaddr_in*>(&ss)->sin_port);
  listenFd_ = fd;
  accepting_ = true;
  loop_.watchFd(fd, kFdRead, [this](uint32_t) { onAccept(); });
  sweepTimer_ = loop_.setTimer(1000, [this] { sweep(); });
  return okStatus();
}

void HttpWsServer::stopAccepting() {
  if (listenFd_ >= 0) {
    loop_.unwatchFd(listenFd_);
    ::close(listenFd_);
    listenFd_ = -1;
  }
  accepting_ = false;
}

void HttpWsServer::closeAll(int code, const std::string& reason) {
  std::vector<ConnectionId> ids;
  for (auto& [id, c] : conns_) ids.push_back(id);
  for (ConnectionId id : ids) close(id, code, reason);
}

HttpWsServer::Conn* HttpWsServer::find(ConnectionId id) {
  auto it = conns_.find(id);
  return it == conns_.end() || it->second->dead ? nullptr : it->second.get();
}

// ---------- accept / read ----------

void HttpWsServer::onAccept() {
  while (accepting_) {
    sockaddr_storage ss{};
    socklen_t sl = sizeof ss;
    int fd = ::accept4(listenFd_, reinterpret_cast<sockaddr*>(&ss), &sl, SOCK_NONBLOCK | SOCK_CLOEXEC);
    if (fd < 0) {
      if (errno == EAGAIN || errno == EWOULDBLOCK) return;
      if (errno == EINTR || errno == ECONNABORTED) continue;
      Log::warn("accept failed", {{"error", std::strerror(errno)}});
      return;
    }
    if (static_cast<int>(conns_.size()) >= opts_.maxConnections) {
      if (metrics_) metrics_->inc("kc_connections_rejected_total");
      ::close(fd);
      continue;
    }
    int one = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
    char ip[INET6_ADDRSTRLEN] = "";
    if (ss.ss_family == AF_INET6) {
      auto* a6 = reinterpret_cast<sockaddr_in6*>(&ss);
      inet_ntop(AF_INET6, &a6->sin6_addr, ip, sizeof ip);
      if (IN6_IS_ADDR_V4MAPPED(&a6->sin6_addr)) inet_ntop(AF_INET, &a6->sin6_addr.s6_addr[12], ip, sizeof ip);
    } else {
      inet_ntop(AF_INET, &reinterpret_cast<sockaddr_in*>(&ss)->sin_addr, ip, sizeof ip);
    }
    auto c = std::make_unique<Conn>();
    c->id = nextId_++;
    c->fd = fd;
    c->peerIp = ip;
    c->ip = ip;
    c->openedAt = c->lastRx = loop_.nowMs();
    ConnectionId id = c->id;
    loop_.watchFd(fd, kFdRead, [this, id](uint32_t ev) { onConnEvent(id, ev); });
    conns_[id] = std::move(c);
    if (metrics_) metrics_->set("kc_connections", static_cast<double>(conns_.size()));
  }
}

void HttpWsServer::onConnEvent(ConnectionId id, uint32_t events) {
  Conn* c = find(id);
  if (!c) return;
  if (events & kFdWrite) flush(*c);
  c = find(id);
  if (!c) return;
  if (events & kFdRead) readable(*c);
  c = find(id);
  if (!c) return;
  if ((events & (kFdError)) || ((events & kFdHangup) && !(events & kFdRead))) scheduleDestroy(id);
}

void HttpWsServer::readable(Conn& c) {
  char buf[16384];
  while (!c.dead) {
    ssize_t n = ::read(c.fd, buf, sizeof buf);
    if (n > 0) {
      c.lastRx = loop_.nowMs();
      if (c.closing) continue;  // discard: we are only waiting for the peer to finish
      if (c.ws) {
        c.parser->push(std::string_view(buf, static_cast<size_t>(n)));
        processWs(c);
      } else {
        c.rx.append(buf, static_cast<size_t>(n));
        processHttp(c);
      }
      continue;
    }
    if (n == 0) { scheduleDestroy(c.id); return; }
    if (errno == EAGAIN || errno == EWOULDBLOCK) return;
    if (errno == EINTR) continue;
    scheduleDestroy(c.id);
    return;
  }
}

// ---------- HTTP ----------

bool HttpWsServer::originAllowed(const std::string& origin) const {
  return std::find(opts_.allowedOrigins.begin(), opts_.allowedOrigins.end(), origin) != opts_.allowedOrigins.end();
}

std::string HttpWsServer::effectiveIp(const Conn& c, const HttpRequest& req) const {
  if (opts_.trustProxyHops <= 0) return c.peerIp;
  const std::string* xff = req.header("x-forwarded-for");
  if (!xff) return c.peerIp;
  std::vector<std::string> parts;
  size_t pos = 0;
  while (pos <= xff->size()) {
    size_t e = xff->find(',', pos);
    if (e == std::string::npos) e = xff->size();
    std::string p = xff->substr(pos, e - pos);
    size_t a = p.find_first_not_of(' '), b = p.find_last_not_of(' ');
    if (a != std::string::npos) parts.push_back(p.substr(a, b - a + 1));
    pos = e + 1;
  }
  size_t hops = static_cast<size_t>(opts_.trustProxyHops);
  if (parts.size() < hops) return c.peerIp;
  return parts[parts.size() - hops];  // the entry appended by our outermost trusted proxy
}

void HttpWsServer::addCors(HttpResponse& r, const std::string& origin) const {
  if (origin.empty() || !originAllowed(origin)) return;
  r.headers.push_back({"Access-Control-Allow-Origin", origin});
  r.headers.push_back({"Vary", "Origin"});
  r.headers.push_back({"Access-Control-Allow-Credentials", "true"});
}

void HttpWsServer::processHttp(Conn& c) {
  while (!c.dead && !c.ws && !c.pendingAsync && !c.closing && !c.rx.empty()) {
    HttpRequest req;
    auto pr = parseHttpRequest(c.rx, opts_.maxHttpHead, opts_.maxHttpBody, req);
    if (pr.status == HttpParseStatus::NeedMore) return;
    if (pr.status == HttpParseStatus::Error) {
      sendHttp(c, jsonError(pr.errorStatus, "BAD_REQUEST", pr.error.c_str()), false, "");
      markClosing(c);
      return;
    }
    c.rx.erase(0, pr.consumed);
    dispatchHttp(c, req);
  }
}

void HttpWsServer::dispatchHttp(Conn& c, HttpRequest& req) {
  const std::string* up = req.header("upgrade");
  const std::string origin = req.header("origin") ? *req.header("origin") : "";
  if (req.path == "/ws" && up && toLower(*up) == "websocket") return handshake(c, req);

  bool keepAlive = true;
  if (const std::string* conn = req.header("connection"); conn && containsToken(*conn, "close")) keepAlive = false;
  c.ip = effectiveIp(c, req);

  if (req.method == "OPTIONS") {
    bool known = false;
    for (auto& [k, h] : routes_) if (k.second == req.path) known = true;
    HttpResponse r;
    if (!known) r = jsonError(404, "NOT_FOUND", "no such route");
    else if (!origin.empty() && !originAllowed(origin)) r = jsonError(403, "ORIGIN_NOT_ALLOWED", "origin not allowed");
    else {
      r.status = 204;
      r.headers.push_back({"Access-Control-Allow-Methods", "GET, POST, PATCH, DELETE, OPTIONS"});
      r.headers.push_back({"Access-Control-Allow-Headers", "Content-Type, X-CSRF-Token"});
      r.headers.push_back({"Access-Control-Max-Age", "600"});
      addCors(r, origin);
    }
    sendHttp(c, std::move(r), keepAlive, "");
    if (!keepAlive) markClosing(c);
    return;
  }

  auto it = routes_.find({req.method, req.path});
  if (it == routes_.end()) {
    bool pathKnown = false;
    for (auto& [k, h] : routes_) if (k.second == req.path) pathKnown = true;
    sendHttp(c, pathKnown ? jsonError(405, "METHOD_NOT_ALLOWED", "method not allowed") : jsonError(404, "NOT_FOUND", "no such route"), keepAlive, origin);
    if (!keepAlive) markClosing(c);
    return;
  }
  c.pendingAsync = true;
  c.keepAliveAfter = keepAlive;
  ++c.seq;
  HttpResponder resp;
  resp.alive_ = alive_;
  resp.server_ = this;
  resp.conn_ = c.id;
  resp.seq_ = c.seq;
  resp.origin_ = origin;
  resp.keepAlive_ = keepAlive;
  HttpHandler handler = it->second;  // copy: handlers may re-enter
  handler(req, c.ip, std::move(resp));
}

void HttpWsServer::sendHttp(Conn& c, HttpResponse r, bool keepAlive, const std::string& origin) {
  addCors(r, origin);
  if (metrics_) metrics_->inc("kc_http_responses_total{status=\"" + std::to_string(r.status) + "\"}");
  queue(c, serializeResponse(r, keepAlive));
}

void HttpWsServer::finishRequest(Conn& c, bool keepAlive) {
  c.pendingAsync = false;
  c.closeCbs.clear();  // the request is answered: do not report the later close as a client abort
  if (!keepAlive) { markClosing(c); return; }
  processHttp(c);
}

void HttpWsServer::handshake(Conn& c, const HttpRequest& req) {
  auto reject = [&](int status, const char* code, const char* msg) {
    sendHttp(c, jsonError(status, code, msg), false, "");
    markClosing(c);
  };
  if (req.method != "GET") return reject(405, "METHOD_NOT_ALLOWED", "upgrade needs GET");
  const std::string* conn = req.header("connection");
  const std::string* ver = req.header("sec-websocket-version");
  const std::string* key = req.header("sec-websocket-key");
  if (!conn || !containsToken(*conn, "upgrade") || !ver || *ver != "13" || !key) return reject(400, "BAD_HANDSHAKE", "not a valid WebSocket handshake");
  std::string rawKey;
  if (!crypto::base64Decode(*key, rawKey) || rawKey.size() != 16) return reject(400, "BAD_HANDSHAKE", "bad Sec-WebSocket-Key");
  const std::string* origin = req.header("origin");
  if (origin ? !originAllowed(*origin) : !opts_.allowNoOrigin) {  // WebSocket hijacking defence
    if (metrics_) metrics_->inc("kc_ws_origin_rejected_total");
    return reject(403, "ORIGIN_NOT_ALLOWED", "origin not allowed");
  }
  c.ip = effectiveIp(c, req);
  if (wsPerIp_[c.ip] >= opts_.maxConnectionsPerIp) {
    if (metrics_) metrics_->inc("kc_connections_rejected_total");
    return reject(429, "TOO_MANY_CONNECTIONS", "too many connections from this address");
  }
  auto digest = crypto::sha1(*key + kWsGuid);
  std::string accept = crypto::base64Encode(std::string_view(reinterpret_cast<const char*>(digest.data()), digest.size()));
  std::string resp = "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: " + accept + "\r\n\r\n";
  c.ws = true;
  c.parser = std::make_unique<WsParser>(static_cast<size_t>(opts_.maxFrameBytes));
  c.lastPing = loop_.nowMs();
  ++wsPerIp_[c.ip];
  c.rx.clear();
  queue(c, resp);
  if (metrics_) metrics_->inc("kc_ws_connections_total");
  if (cb_.onOpen) cb_.onOpen(c.id, c.ip);
}

// ---------- WebSocket ----------

void HttpWsServer::processWs(Conn& c) {
  ConnectionId id = c.id;
  WsMessage m;
  std::optional<WsProtocolError> err;
  while (true) {
    Conn* cur = find(id);
    if (!cur || cur->closing) return;
    m = WsMessage{};
    err.reset();
    if (!cur->parser->next(m, err)) return;
    if (err) { close(id, err->closeCode, err->reason); return; }
    switch (m.op) {
      case WsOp::Text:
        if (cb_.onMessage) cb_.onMessage(id, m.payload);
        break;
      case WsOp::Binary: close(id, 1003, "binary messages are not supported"); return;
      case WsOp::Ping: queue(*cur, encodeWsFrame(WsOp::Pong, m.payload)); break;
      case WsOp::Pong: break;
      case WsOp::Close:
        queue(*cur, encodeWsClose(1000, ""));
        markClosing(*cur);
        return;
    }
  }
}

void HttpWsServer::send(ConnectionId to, const Json& message) {
  Conn* c = find(to);
  if (!c || !c->ws || c->closing) return;
  queue(*c, encodeWsFrame(WsOp::Text, message.dump()));
}

void HttpWsServer::close(ConnectionId id, int code, const std::string& reason) {
  Conn* c = find(id);
  if (!c || c->closing) return;
  if (c->ws) queue(*c, encodeWsClose(code, reason));
  markClosing(*c);
}

// ---------- output ----------

void HttpWsServer::queue(Conn& c, std::string data) {
  if (c.dead) return;
  if (c.txBytes + data.size() > static_cast<size_t>(opts_.outboundQueueMaxBytes) && !c.closing) {
    if (metrics_) metrics_->inc("kc_slow_consumers_dropped_total");
    Log::warn("dropping slow consumer", {{"conn", c.id}});
    scheduleDestroy(c.id);
    return;
  }
  c.txBytes += data.size();
  c.txq.push_back(std::move(data));
  flush(c);
}

void HttpWsServer::flush(Conn& c) {
  while (!c.dead && !c.txq.empty()) {
    std::string& front = c.txq.front();
    ssize_t n = ::send(c.fd, front.data() + c.txOffset, front.size() - c.txOffset, MSG_NOSIGNAL);
    if (n > 0) {
      c.txOffset += static_cast<size_t>(n);
      c.txBytes -= static_cast<size_t>(n);
      if (c.txOffset == front.size()) { c.txq.pop_front(); c.txOffset = 0; }
      continue;
    }
    if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
      if (!c.writeWatched) { loop_.modifyFd(c.fd, kFdRead | kFdWrite); c.writeWatched = true; }
      return;
    }
    if (n < 0 && errno == EINTR) continue;
    scheduleDestroy(c.id);
    return;
  }
  if (c.writeWatched && c.txq.empty()) { loop_.modifyFd(c.fd, kFdRead); c.writeWatched = false; }
  if (c.closing && c.txq.empty()) finishClosing(c);
}

void HttpWsServer::markClosing(Conn& c) {
  if (c.closing) return;
  c.closing = true;
  c.closingSince = loop_.nowMs();
  if (c.txq.empty()) finishClosing(c);
}

// Lingering close: send FIN, then keep reading and discarding until the peer closes (or the sweep gives up
// after two seconds). Closing a socket that still has unread input makes the kernel send RST, which can
// destroy the close frame or HTTP error response we just wrote.
void HttpWsServer::finishClosing(Conn& c) {
  if (c.shutdownSent) return;
  c.shutdownSent = true;
  ::shutdown(c.fd, SHUT_WR);
}

void HttpWsServer::scheduleDestroy(ConnectionId id) {
  Conn* c = find(id);
  if (!c) return;
  c->dead = true;  // stop processing immediately; the object is freed on the next loop turn
  loop_.unwatchFd(c->fd);
  loop_.post([this, id, alive = alive_] { if (*alive) destroyNow(id); });
}

void HttpWsServer::destroyNow(ConnectionId id) {
  auto it = conns_.find(id);
  if (it == conns_.end()) return;
  std::unique_ptr<Conn> c = std::move(it->second);
  conns_.erase(it);
  ::close(c->fd);
  if (c->ws) {
    auto w = wsPerIp_.find(c->ip);
    if (w != wsPerIp_.end() && --w->second <= 0) wsPerIp_.erase(w);
  }
  auto cbs = std::move(c->closeCbs);
  for (auto& cb : cbs) cb();  // clients that vanished before their async reply
  if (c->ws && cb_.onClose) cb_.onClose(id);
  if (metrics_) metrics_->set("kc_connections", static_cast<double>(conns_.size()));
}

void HttpWsServer::sweep() {
  int64_t now = loop_.nowMs();
  std::vector<ConnectionId> timedOut, pingNeeded, stuckClosing;
  for (auto& [id, c] : conns_) {
    if (c->dead) continue;
    if (c->closing) { if (now - c->closingSince > 2000) stuckClosing.push_back(id); continue; }
    if (c->ws) {
      if (now - c->lastRx > 2LL * opts_.pingIntervalMs) timedOut.push_back(id);
      else if (now - c->lastPing >= opts_.pingIntervalMs) pingNeeded.push_back(id);
    } else if (!c->pendingAsync && now - c->lastRx > opts_.httpIdleMs) {
      timedOut.push_back(id);  // slowloris and idle keep-alive connections
    }
  }
  for (ConnectionId id : stuckClosing) scheduleDestroy(id);
  for (ConnectionId id : timedOut) {
    Conn* c = find(id);
    if (!c) continue;
    if (c->ws) close(id, 1001, "ping timeout");
    else scheduleDestroy(id);
  }
  for (ConnectionId id : pingNeeded) {
    Conn* c = find(id);
    if (!c) continue;
    c->lastPing = now;
    queue(*c, encodeWsFrame(WsOp::Ping, ""));
  }
  sweepTimer_ = loop_.setTimer(1000, [this] { sweep(); });
}

}  // namespace kc
