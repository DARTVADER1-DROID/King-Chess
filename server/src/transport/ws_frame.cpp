#include "transport/ws_frame.hpp"

#include <cstdint>

#include "util/utf8.hpp"

namespace kc {

static WsProtocolError perr(int code, const char* why) { return WsProtocolError{code, why}; }

bool WsParser::next(WsMessage& msg, std::optional<WsProtocolError>& err) {
  if (failed_) return false;
  while (true) {
    if (buf_.size() < 2) return false;
    const unsigned char b0 = static_cast<unsigned char>(buf_[0]), b1 = static_cast<unsigned char>(buf_[1]);
    const bool fin = (b0 & 0x80) != 0;
    const int opcode = b0 & 0x0F;
    if (b0 & 0x70) { failed_ = true; err = perr(1002, "reserved bits set"); return true; }
    if (!(b1 & 0x80)) { failed_ = true; err = perr(1002, "client frames must be masked"); return true; }
    uint64_t len = b1 & 0x7F;
    size_t hdr = 2;
    if (len == 126) {
      if (buf_.size() < 4) return false;
      len = (static_cast<uint64_t>(static_cast<unsigned char>(buf_[2])) << 8) | static_cast<unsigned char>(buf_[3]);
      hdr = 4;
    } else if (len == 127) {
      if (buf_.size() < 10) return false;
      len = 0;
      for (int i = 0; i < 8; ++i) len = (len << 8) | static_cast<unsigned char>(buf_[2 + i]);
      hdr = 10;
    }
    const bool control = opcode >= 8;
    if (control && (!fin || len > 125)) { failed_ = true; err = perr(1002, "invalid control frame"); return true; }
    if (len > max_ || partial_.size() + len > max_) { failed_ = true; err = perr(1009, "message too large"); return true; }
    if (buf_.size() < hdr + 4 + len) return false;
    unsigned char mask[4];
    for (int i = 0; i < 4; ++i) mask[i] = static_cast<unsigned char>(buf_[hdr + i]);
    std::string payload(buf_, hdr + 4, static_cast<size_t>(len));
    for (size_t i = 0; i < payload.size(); ++i) payload[i] = static_cast<char>(static_cast<unsigned char>(payload[i]) ^ mask[i & 3]);
    buf_.erase(0, hdr + 4 + static_cast<size_t>(len));

    switch (opcode) {
      case 0x8: {
        msg = WsMessage{};
        msg.op = WsOp::Close;
        if (payload.size() == 1) { failed_ = true; err = perr(1002, "bad close payload"); return true; }
        if (payload.size() >= 2) {
          msg.closeCode = (static_cast<unsigned char>(payload[0]) << 8) | static_cast<unsigned char>(payload[1]);
          if (!isValidUtf8(std::string_view(payload).substr(2))) { failed_ = true; err = perr(1007, "close reason is not UTF-8"); return true; }
        }
        return true;
      }
      case 0x9: msg = WsMessage{WsOp::Ping, std::move(payload), 1005}; return true;
      case 0xA: msg = WsMessage{WsOp::Pong, std::move(payload), 1005}; return true;
      case 0x1:
      case 0x2:
        if (inMessage_) { failed_ = true; err = perr(1002, "new message started before the previous finished"); return true; }
        partialOp_ = opcode == 1 ? WsOp::Text : WsOp::Binary;
        partial_ = std::move(payload);
        inMessage_ = !fin;
        break;
      case 0x0:
        if (!inMessage_) { failed_ = true; err = perr(1002, "unexpected continuation frame"); return true; }
        partial_ += payload;
        if (fin) inMessage_ = false;
        break;
      default: failed_ = true; err = perr(1002, "unknown opcode"); return true;
    }
    if (!inMessage_) {
      if (partialOp_ == WsOp::Text && !isValidUtf8(partial_)) { failed_ = true; err = perr(1007, "text is not valid UTF-8"); return true; }
      msg = WsMessage{partialOp_, std::move(partial_), 1005};
      partial_.clear();
      return true;
    }
  }
}

std::string encodeWsFrame(WsOp op, std::string_view payload) {
  std::string out;
  out.push_back(static_cast<char>(0x80 | static_cast<int>(op)));
  if (payload.size() < 126) out.push_back(static_cast<char>(payload.size()));
  else if (payload.size() <= 0xFFFF) {
    out.push_back(126);
    out.push_back(static_cast<char>(payload.size() >> 8));
    out.push_back(static_cast<char>(payload.size() & 0xFF));
  } else {
    out.push_back(127);
    for (int i = 7; i >= 0; --i) out.push_back(static_cast<char>((static_cast<uint64_t>(payload.size()) >> (i * 8)) & 0xFF));
  }
  out.append(payload);
  return out;
}

std::string encodeWsClose(int code, std::string_view reason) {
  std::string p;
  p.push_back(static_cast<char>(code >> 8));
  p.push_back(static_cast<char>(code & 0xFF));
  p.append(reason.substr(0, 100));
  return encodeWsFrame(WsOp::Close, p);
}

}  // namespace kc
