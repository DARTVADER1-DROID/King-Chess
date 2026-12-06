#include "kc_test.hpp"
#include "util/config.hpp"
#include "util/crypto.hpp"
#include "util/json.hpp"
#include "util/lru_cache.hpp"
#include "util/rate_limiter.hpp"
#include "util/utf8.hpp"

using namespace kc;

TEST(json_roundtrip_and_types) {
  auto r = Json::parse(R"({"a":1,"b":[true,null,"x\n\u00e9"],"c":{"d":-2.5e1},"e":"\ud83d\ude00"})");
  CHECK(r.ok());
  const Json& j = r.value();
  CHECK_EQ(j.find("a")->integer(), 1);
  CHECK(j.find("b")->items()[0].boolean());
  CHECK(j.find("b")->items()[1].isNull());
  CHECK_EQ(j.find("b")->items()[2].str(), std::string("x\n\xc3\xa9"));
  CHECK_EQ(j.find("c")->find("d")->number(), -25.0);
  CHECK_EQ(j.find("e")->str(), std::string("\xf0\x9f\x98\x80"));
  auto again = Json::parse(j.dump());
  CHECK(again.ok());
  CHECK_EQ(again.value().dump(), j.dump());
}

TEST(json_rejects_malformed_input) {
  for (const char* bad : {"", "{", "[1,]", "{\"a\":}", "{'a':1}", "01", "1.", "\"abc", "{\"a\":1,\"a\":2}", "[1] x", "nul", "\"\\x\"",
                          "\"\\ud800\"", "\"a\nb\"", "-", "1e", "{\"a\" 1}"})
    CHECK(!Json::parse(bad).ok());
  std::string deep(100, '[');
  CHECK(!Json::parse(deep + std::string(100, ']'), 16).ok());  // depth limit
  CHECK(Json::parse("[[[1]]]", 16).ok());
}

TEST(json_object_builder_and_escaping) {
  Json o = Json::object();
  o["k"] = "q\"\\\x01";
  o["n"] = 5;
  o["list"] = Json::array();
  o["list"].push(1);
  CHECK_EQ(o.dump(), std::string("{\"k\":\"q\\\"\\\\\\u0001\",\"n\":5,\"list\":[1]}"));
  CHECK(o.find("missing") == nullptr);
}

TEST(utf8_validation) {
  size_t n = 0;
  CHECK(isValidUtf8("h\xc3\xa9llo", &n));
  CHECK_EQ(n, 5u);
  CHECK(!isValidUtf8("\xc0\xaf"));            // overlong
  CHECK(!isValidUtf8("\xed\xa0\x80"));        // surrogate
  CHECK(!isValidUtf8("\xf4\x90\x80\x80"));    // beyond U+10FFFF
  CHECK(!isValidUtf8("\xe2\x82"));            // truncated
}

static std::string hex(const std::string& s) { return crypto::hexEncode(s); }
static std::string raw(const std::array<uint8_t, 32>& a) { return std::string(reinterpret_cast<const char*>(a.data()), a.size()); }
static std::string raw20(const std::array<uint8_t, 20>& a) { return std::string(reinterpret_cast<const char*>(a.data()), a.size()); }

TEST(crypto_known_answer_tests) {
  CHECK_EQ(hex(raw20(crypto::sha1("abc"))), std::string("a9993e364706816aba3e25717850c26c9cd0d89d"));
  CHECK_EQ(hex(raw(crypto::sha256("abc"))), std::string("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
  CHECK_EQ(hex(raw(crypto::sha256(""))), std::string("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
  CHECK_EQ(hex(raw(crypto::hmacSha256("key", "The quick brown fox jumps over the lazy dog"))),
           std::string("f7bc83f430538424b13298e6aa6fb143ef4d59a14946175997479dbc2d1a3cd8"));
  // RFC 6070-style vector for PBKDF2-HMAC-SHA256 (password/salt, 1 iteration, 32 bytes)
  CHECK_EQ(hex(crypto::pbkdf2Sha256("password", "salt", 1, 32)), std::string("120fb6cffcf8b32c43e7225256c4f837a86548c92ccc35480805987cb70be17b"));
  CHECK_EQ(hex(crypto::pbkdf2Sha256("password", "salt", 4096, 32)), std::string("c5e478d59288c841aa530db6845c4c8d962893a001ce4e11a4963873aa98134a"));
  // RFC 6455 example handshake
  auto d = crypto::sha1(std::string("dGhlIHNhbXBsZSBub25jZQ==") + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11");
  CHECK_EQ(crypto::base64Encode(raw20(d)), std::string("s3pPLMBiTxaQ9kYGzzhZRbK+xOo="));
}

TEST(base64_and_tokens) {
  std::string out;
  CHECK(crypto::base64Decode("Zm9vYmFy", out) && out == "foobar");
  CHECK(crypto::base64Decode("Zm9vYg==", out) && out == "foob");
  CHECK(!crypto::base64Decode("Zm9v*mFy", out));
  CHECK(!crypto::base64Decode("Zm9", out));
  CHECK_EQ(crypto::base64Encode("fo"), std::string("Zm8="));
  std::string t1 = crypto::randomToken(32), t2 = crypto::randomToken(32);
  CHECK(t1 != t2 && t1.size() >= 42);
  CHECK(crypto::constantTimeEquals("abc", "abc") && !crypto::constantTimeEquals("abc", "abd") && !crypto::constantTimeEquals("abc", "ab"));
  std::string u = crypto::uuid4();
  CHECK_EQ(u.size(), 36u);
  CHECK(u[14] == '4');
}

TEST(token_bucket_and_keyed_limiter) {
  TokenBucket b(3, 1);  // 3 burst, 1/s
  CHECK(b.allow(0) && b.allow(0) && b.allow(0));
  CHECK(!b.allow(0));
  CHECK(b.retryAfterMs(0) > 900 && b.retryAfterMs(0) <= 1001);
  CHECK(!b.allow(500));
  CHECK(b.allow(1100));
  KeyedRateLimiter k(1, 0.1, 2);
  int64_t retry = 0;
  CHECK(k.allow("a", 0) && !k.allow("a", 0, &retry) && retry > 0);
  CHECK(k.allow("b", 0));
  CHECK(!k.allow("c", 0));  // bounded memory: refuses new keys when full
  k.sweep(100 * 60 * 1000);
  CHECK(k.allow("c", 100 * 60 * 1000));
}

TEST(lru_cache_capacity_and_ttl) {
  LruCache<std::string, int> c(2, 1000);
  c.put("a", 1, 0);
  c.put("b", 2, 0);
  CHECK(c.get("a", 10).has_value());  // touch a
  c.put("c", 3, 20);                  // evicts b
  CHECK(!c.get("b", 30).has_value());
  CHECK(c.get("a", 30).has_value() && c.get("c", 30).has_value());
  CHECK(!c.get("a", 5000).has_value());  // expired
  LruCache<std::string, int> off(0, 1000);
  off.put("x", 1, 0);
  CHECK(!off.get("x", 0).has_value());
}

TEST(config_defaults_validation_and_aggregation) {
  auto ok = Config::fromEnv({});
  CHECK(ok.ok() && ok.value().port == 3001 && !ok.value().httpAnalysisEnabled && ok.value().maxFrameBytes == 4096);
  auto c = Config::fromEnv({{"KC_PORT", "8080"}, {"KC_ALLOWED_ORIGINS", "https://a.example, https://b.example"}, {"KC_HTTP_ANALYSIS", "true"}});
  CHECK(c.ok() && c.value().port == 8080 && c.value().allowedOrigins.size() == 2 && c.value().httpAnalysisEnabled);
  auto bad = Config::fromEnv({{"KC_PORT", "99999"}, {"KC_ENGINE_POOL_SIZE", "x"}, {"KC_ALLOWED_ORIGINS", "ftp://x"}, {"KC_COOKIE_SAMESITE", "None"}, {"KC_COOKIE_SECURE", "false"}, {"KC_LOG_LEVEL", "loud"}});
  CHECK(!bad.ok());
  if (!bad.ok()) {
    for (const char* k : {"KC_PORT", "KC_ENGINE_POOL_SIZE", "KC_ALLOWED_ORIGINS", "KC_COOKIE_SAMESITE", "KC_LOG_LEVEL"})
      CHECK(bad.error().message.find(k) != std::string::npos);
  }
}

TEST_MAIN("util")
