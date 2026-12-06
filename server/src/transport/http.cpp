#include "transport/http.hpp"

#include <algorithm>
#include <charconv>

namespace kc {

std::string toLower(std::string_view s) {
  std::string out(s);
  for (auto& c : out) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  return out;
}

const char* httpReason(int s) {
  switch (s) {
    case 101: return "Switching Protocols";
    case 200: return "OK";
    case 204: return "No Content";
    case 400: return "Bad Request";
    case 401: return "Unauthorized";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 408: return "Request Timeout";
    case 409: return "Conflict";
    case 411: return "Length Required";
    case 413: return "Payload Too Large";
    case 429: return "Too Many Requests";
    case 431: return "Request Header Fields Too Large";
    case 500: return "Internal Server Error";
    case 501: return "Not Implemented";
    case 503: return "Service Unavailable";
    default: return "Unknown";
  }
}

static HttpParseResult err(int status, const char* why) {
  HttpParseResult r;
  r.status = HttpParseStatus::Error;
  r.errorStatus = status;
  r.error = why;
  return r;
}

HttpParseResult parseHttpRequest(std::string_view buf, size_t maxHead, size_t maxBody, HttpRequest& out) {
  size_t end = buf.find("\r\n\r\n");
  if (end == std::string_view::npos) {
    if (buf.size() > maxHead) return err(431, "header section too large");
    return {};
  }
  if (end + 4 > maxHead) return err(431, "header section too large");
  std::string_view head = buf.substr(0, end);

  size_t lineEnd = head.find("\r\n");
  std::string_view reqLine = head.substr(0, lineEnd);
  size_t s1 = reqLine.find(' ');
  size_t s2 = s1 == std::string_view::npos ? s1 : reqLine.find(' ', s1 + 1);
  if (s1 == std::string_view::npos || s2 == std::string_view::npos) return err(400, "malformed request line");
  out = HttpRequest{};
  out.method = std::string(reqLine.substr(0, s1));
  std::string_view target = reqLine.substr(s1 + 1, s2 - s1 - 1);
  std::string_view version = reqLine.substr(s2 + 1);
  if (version != "HTTP/1.1" && version != "HTTP/1.0") return err(400, "unsupported HTTP version");
  if (target.empty() || target[0] != '/') return err(400, "bad request target");
  for (char c : out.method) if (c < 'A' || c > 'Z') return err(400, "bad method");
  for (unsigned char c : target) if (c <= 0x20 || c == 0x7f) return err(400, "bad request target");
  size_t q = target.find('?');
  out.path = std::string(target.substr(0, q));
  if (q != std::string_view::npos) out.query = std::string(target.substr(q + 1));

  size_t pos = lineEnd == std::string_view::npos ? head.size() : lineEnd + 2;
  while (pos < head.size()) {
    size_t e = head.find("\r\n", pos);
    if (e == std::string_view::npos) e = head.size();
    std::string_view line = head.substr(pos, e - pos);
    pos = e + 2;
    size_t colon = line.find(':');
    if (colon == std::string_view::npos || colon == 0) return err(400, "malformed header");
    std::string name = toLower(line.substr(0, colon));
    for (char c : name) if (c <= 0x20 || c == 0x7f) return err(400, "malformed header name");
    std::string_view value = line.substr(colon + 1);
    while (!value.empty() && (value.front() == ' ' || value.front() == '\t')) value.remove_prefix(1);
    while (!value.empty() && (value.back() == ' ' || value.back() == '\t')) value.remove_suffix(1);
    auto it = out.headers.find(name);
    if (it != out.headers.end()) {
      if (name == "content-length" || name == "host") return err(400, "duplicate header");
      it->second += ", " + std::string(value);
    } else {
      out.headers[name] = std::string(value);
    }
  }
  if (out.headers.count("transfer-encoding")) return err(501, "chunked bodies are not supported");

  size_t bodyLen = 0;
  if (auto cl = out.headers.find("content-length"); cl != out.headers.end()) {
    auto r = std::from_chars(cl->second.data(), cl->second.data() + cl->second.size(), bodyLen);
    if (r.ec != std::errc() || r.ptr != cl->second.data() + cl->second.size()) return err(400, "bad content-length");
    if (bodyLen > maxBody) return err(413, "body too large");
  }
  if (buf.size() < end + 4 + bodyLen) return {};
  out.body = std::string(buf.substr(end + 4, bodyLen));
  HttpParseResult ok;
  ok.status = HttpParseStatus::Complete;
  ok.consumed = end + 4 + bodyLen;
  return ok;
}

std::string serializeResponse(const HttpResponse& r, bool keepAlive) {
  std::string out = "HTTP/1.1 " + std::to_string(r.status) + " " + httpReason(r.status) + "\r\n";
  if (r.status != 204 && r.status != 101) {
    out += "Content-Type: " + r.contentType + "\r\n";
    out += "Content-Length: " + std::to_string(r.body.size()) + "\r\n";
  }
  out += "X-Content-Type-Options: nosniff\r\nCache-Control: no-store\r\n";
  for (const auto& [k, v] : r.headers) out += k + ": " + v + "\r\n";
  out += keepAlive ? "Connection: keep-alive\r\n" : "Connection: close\r\n";
  out += "\r\n";
  if (r.status != 204 && r.status != 101) out += r.body;
  return out;
}

}  // namespace kc
