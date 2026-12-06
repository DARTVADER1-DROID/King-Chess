#pragma once
// RFC 6455 framing: incremental parser (client frames) and encoder (server frames).
#include <optional>
#include <string>
#include <string_view>

namespace kc {

enum class WsOp { Text = 1, Binary = 2, Close = 8, Ping = 9, Pong = 10 };

struct WsMessage {
  WsOp op = WsOp::Text;
  std::string payload;
  int closeCode = 1005;  // for Close messages
};

struct WsProtocolError {
  int closeCode = 1002;
  std::string reason;
};

class WsParser {
 public:
  explicit WsParser(size_t maxMessageBytes) : max_(maxMessageBytes) {}

  void push(std::string_view data) { buf_.append(data); }

  // Returns true and fills exactly one of `msg` / `err` when something is ready.
  // Returns false when more bytes are needed.
  bool next(WsMessage& msg, std::optional<WsProtocolError>& err);

 private:
  std::string buf_;
  std::string partial_;
  WsOp partialOp_ = WsOp::Text;
  bool inMessage_ = false;
  size_t max_;
  bool failed_ = false;
};

std::string encodeWsFrame(WsOp op, std::string_view payload);
std::string encodeWsClose(int code, std::string_view reason);

}  // namespace kc
