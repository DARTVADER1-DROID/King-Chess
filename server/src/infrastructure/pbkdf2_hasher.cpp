#include "infrastructure/pbkdf2_hasher.hpp"

#include <charconv>

#include "util/crypto.hpp"

namespace kc {

static std::string encode(uint32_t iters, const std::string& salt, const std::string& dk) {
  return "pbkdf2-sha256$" + std::to_string(iters) + "$" + crypto::base64Encode(salt) + "$" + crypto::base64Encode(dk);
}

std::string Pbkdf2Hasher::hash(const std::string& password) const {
  std::string salt(16, '\0');
  crypto::randomBytes(salt.data(), salt.size());
  return encode(iterations_, salt, crypto::pbkdf2Sha256(password, salt, iterations_, 32));
}

bool Pbkdf2Hasher::verify(const std::string& password, const std::string& stored) const {
  if (stored.rfind("pbkdf2-sha256$", 0) != 0) return false;
  size_t a = stored.find('$', 14), b = a == std::string::npos ? a : stored.find('$', a + 1);
  if (a == std::string::npos || b == std::string::npos) return false;
  uint32_t iters = 0;
  auto r = std::from_chars(stored.data() + 14, stored.data() + a, iters);
  if (r.ec != std::errc() || iters < 1 || iters > 10000000) return false;
  std::string salt, expect;
  if (!crypto::base64Decode(stored.substr(a + 1, b - a - 1), salt) || !crypto::base64Decode(stored.substr(b + 1), expect) || expect.empty()) return false;
  return crypto::constantTimeEquals(crypto::pbkdf2Sha256(password, salt, iters, expect.size()), expect);
}

std::string Pbkdf2Hasher::dummyHash() const {
  static const std::string kSalt = "kc-dummy-salt-16";
  return encode(iterations_, kSalt, std::string(32, 'x'));  // same cost as a real hash, never matches
}

}  // namespace kc
