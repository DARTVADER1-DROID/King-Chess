#include <cstdint>
#include "kc_test.hpp"
#include "transport/http.hpp"
#include "transport/ws_frame.hpp"

using namespace kc;

static std::string maskedFrame(int op, const std::string& payload, bool fin = true, bool mask = true) {
  std::string out;
  out.push_back(static_cast<char>((fin ? 0x80 : 0) | op));
  size_t n = payload.size();
  if (n < 126) out.push_back(static_cast<char>((mask ? 0x80 : 0) | n));
  else if (n <= 0xFFFF) { out.push_back(static_cast<char>((mask ? 0x80 : 0) | 126)); out.push_back(static_cast<char>(n >> 8)); out.push_back(static_cast<char>(n & 255)); }
  else { out.push_back(static_cast<char>((mask ? 0x80 : 0) | 127)); for (int i = 7; i >= 0; --i) out.push_back(static_cast<char>((static_cast<uint64_t>(n) >> (i * 8)) & 255)); }
  const unsigned char key[4] = {0x12, 0x34, 0x56, 0x78};
  if (mask) {
    out.append(reinterpret_cast<const char*>(key), 4);
    for (size_t i = 0; i < n; ++i) out.push_back(static_cast<char>(static_cast<unsigned char>(payload[i]) ^ key[i & 3]));
  } else out += payload;
  return out;
}

TEST(http_parses_request_with_body_and_headers) {
  HttpRequest r;
  std::string raw = "POST /api/analysis?x=1 HTTP/1.1\r\nHost: a\r\nContent-Length: 5\r\nX-Test:  v \r\nOrigin: http://o\r\n\r\nhello";
  auto p = parseHttpRequest(raw + "GET /next", 8192, 100, r);
  CHECK(p.status == HttpParseStatus::Complete);
  CHECK_EQ(p.consumed, raw.size());
  CHECK_EQ(r.method, std::string("POST"));
  CHECK_EQ(r.path, std::string("/api/analysis"));
  CHECK_EQ(r.query, std::string("x=1"));
  CHECK_EQ(r.body, std::string("hello"));
  CHECK_EQ(*r.header("x-test"), std::string("v"));
}

TEST(http_incremental_and_limits) {
  HttpRequest r;
  CHECK(parseHttpRequest("GET / HTTP/1.1\r\nHost: a\r\n", 8192, 10, r).status == HttpParseStatus::NeedMore);
  CHECK(parseHttpRequest("POST / HTTP/1.1\r\nContent-Length: 4\r\n\r\nab", 8192, 10, r).status == HttpParseStatus::NeedMore);
  auto big = parseHttpRequest("POST / HTTP/1.1\r\nContent-Length: 11\r\n\r\n", 8192, 10, r);
  CHECK(big.status == HttpParseStatus::Error && big.errorStatus == 413);
  auto head = parseHttpRequest(std::string(9000, 'a'), 8192, 10, r);
  CHECK(head.status == HttpParseStatus::Error && head.errorStatus == 431);
}

TEST(http_rejects_malformed_requests) {
  HttpRequest r;
  for (const char* bad : {"GARBAGE\r\n\r\n", "GET / HTTP/2\r\n\r\n", "GET nope HTTP/1.1\r\n\r\n", "get / HTTP/1.1\r\n\r\n",
                          "GET / HTTP/1.1\r\nbad header\r\n\r\n", "POST / HTTP/1.1\r\nContent-Length: 1\r\nContent-Length: 1\r\n\r\nx",
                          "POST / HTTP/1.1\r\nContent-Length: abc\r\n\r\n", "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n"})
    CHECK(parseHttpRequest(bad, 8192, 100, r).status == HttpParseStatus::Error);
}

TEST(http_response_serialisation) {
  HttpResponse r;
  r.body = "{}";
  r.headers.push_back({"X-A", "b"});
  std::string s = serializeResponse(r, false);
  CHECK(s.find("HTTP/1.1 200 OK\r\n") == 0);
  CHECK(s.find("Content-Length: 2\r\n") != std::string::npos);
  CHECK(s.find("Connection: close") != std::string::npos);
  CHECK(s.find("X-Content-Type-Options: nosniff") != std::string::npos);
  r.status = 204;
  CHECK(serializeResponse(r, true).find("Content-Length") == std::string::npos);
}

static bool next(WsParser& p, WsMessage& m, std::optional<WsProtocolError>& e) { e.reset(); return p.next(m, e); }

TEST(ws_parses_text_across_arbitrary_chunking) {
  WsParser p(4096);
  std::string f = maskedFrame(1, "hello world");
  WsMessage m;
  std::optional<WsProtocolError> e;
  for (size_t i = 0; i < f.size() - 1; ++i) { p.push(f.substr(i, 1)); CHECK(!next(p, m, e)); }
  p.push(f.substr(f.size() - 1));
  CHECK(next(p, m, e) && !e && m.op == WsOp::Text && m.payload == "hello world");
}

TEST(ws_extended_lengths_and_fragmentation) {
  WsParser p(100000);
  std::string big(70000, 'a');
  p.push(maskedFrame(1, big));
  WsMessage m;
  std::optional<WsProtocolError> e;
  CHECK(next(p, m, e) && !e && m.payload.size() == 70000);
  std::string mid = maskedFrame(1, "ab", false) + maskedFrame(9, "pp") + maskedFrame(0, "cd", true);  // ping may interleave
  p.push(mid);
  CHECK(next(p, m, e) && m.op == WsOp::Ping);
  CHECK(next(p, m, e) && m.op == WsOp::Text && m.payload == "abcd");
}

TEST(ws_protocol_errors) {
  WsMessage m;
  std::optional<WsProtocolError> e;
  { WsParser p(100); p.push(maskedFrame(1, "x", true, false)); CHECK(next(p, m, e) && e && e->closeCode == 1002); }   // unmasked
  { WsParser p(100); p.push(maskedFrame(1, std::string(200, 'x'))); CHECK(next(p, m, e) && e && e->closeCode == 1009); }  // too big
  { WsParser p(100); p.push(maskedFrame(9, "x", false)); CHECK(next(p, m, e) && e && e->closeCode == 1002); }           // fragmented control
  { WsParser p(100); p.push(maskedFrame(0, "x")); CHECK(next(p, m, e) && e && e->closeCode == 1002); }                  // stray continuation
  { WsParser p(100); p.push(maskedFrame(1, "a", false) + maskedFrame(1, "b")); CHECK(next(p, m, e) && e && e->closeCode == 1002); }
  { WsParser p(100); p.push(maskedFrame(1, "\xff\xfe")); CHECK(next(p, m, e) && e && e->closeCode == 1007); }           // bad UTF-8
  { WsParser p(100); p.push(maskedFrame(3, "x")); CHECK(next(p, m, e) && e && e->closeCode == 1002); }                  // reserved opcode
  { WsParser p(100); std::string f = maskedFrame(1, "x"); f[0] = static_cast<char>(f[0] | 0x40); p.push(f); CHECK(next(p, m, e) && e && e->closeCode == 1002); }  // RSV1
  { WsParser p(1000); p.push(maskedFrame(8, std::string("\x03\xe8", 2) + "bye")); CHECK(next(p, m, e) && !e && m.op == WsOp::Close && m.closeCode == 1000); }
  { WsParser p(1000); p.push(maskedFrame(8, "x")); CHECK(next(p, m, e) && e && e->closeCode == 1002); }                 // 1-byte close payload
}

TEST(ws_encoder) {
  std::string f = encodeWsFrame(WsOp::Text, "hi");
  CHECK_EQ(f.size(), 4u);
  CHECK_EQ(static_cast<unsigned char>(f[0]), 0x81u);
  std::string big = encodeWsFrame(WsOp::Text, std::string(300, 'x'));
  CHECK_EQ(static_cast<unsigned char>(big[1]), 126u);
  CHECK_EQ(big.size(), 304u);
  std::string c = encodeWsClose(1001, "bye");
  CHECK_EQ(static_cast<unsigned char>(c[0]), 0x88u);
  CHECK_EQ(static_cast<unsigned char>(c[2]), 0x03u);
  CHECK_EQ(static_cast<unsigned char>(c[3]), 0xE9u);
}

TEST_MAIN("transport")
