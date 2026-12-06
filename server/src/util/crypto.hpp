#pragma once
// Dependency-free SHA-1, SHA-256, HMAC, PBKDF2, base64, hex and random helpers.
#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace kc::crypto {

std::array<uint8_t, 20> sha1(std::string_view data);
std::array<uint8_t, 32> sha256(std::string_view data);
std::array<uint8_t, 32> hmacSha256(std::string_view key, std::string_view data);
std::string pbkdf2Sha256(std::string_view password, std::string_view salt, uint32_t iterations, size_t outLen);

std::string base64Encode(std::string_view data);
bool base64Decode(std::string_view in, std::string& out);
std::string base64UrlEncode(std::string_view data);
std::string hexEncode(std::string_view data);

bool constantTimeEquals(std::string_view a, std::string_view b);

void randomBytes(void* buf, size_t n);
std::string randomToken(size_t bytes);  // base64url, unpadded
std::string uuid4();

}  // namespace kc::crypto
