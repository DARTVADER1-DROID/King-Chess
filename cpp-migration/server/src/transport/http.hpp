#pragma once
// Minimal, strict HTTP/1.1 request parsing and response serialisation.
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace kc {

struct HttpRequest {
  std::string method;
  std::string path;
  std::string query;
  std::map<std::string, std::string> headers;  // names lower-cased
  std::string body;

  const std::string* header(const std::string& lowerName) const {
    auto it = headers.find(lowerName);
    return it == headers.end() ? nullptr : &it->second;
  }
};

struct HttpResponse {
  int status = 200;
  std::string contentType = "application/json";
  std::string body;
  std::vector<std::pair<std::string, std::string>> headers;
};

enum class HttpParseStatus { NeedMore, Complete, Error };

struct HttpParseResult {
  HttpParseStatus status = HttpParseStatus::NeedMore;
  size_t consumed = 0;
  int errorStatus = 400;
  std::string error;
};

// Parses one request from the front of `buf`. Supports Content-Length bodies only.
HttpParseResult parseHttpRequest(std::string_view buf, size_t maxHead, size_t maxBody, HttpRequest& out);

const char* httpReason(int status);
std::string serializeResponse(const HttpResponse& r, bool keepAlive);
std::string toLower(std::string_view s);

}  // namespace kc
