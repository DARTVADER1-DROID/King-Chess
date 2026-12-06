#pragma once
#include <cstdint>

#include "application/account_ports.hpp"

namespace kc {

// PBKDF2-HMAC-SHA256 (dependency-free). Format: pbkdf2-sha256$<iterations>$<salt b64>$<hash b64>.
// A libargon2 adapter can replace this behind IPasswordHasher without touching the application layer.
class Pbkdf2Hasher final : public IPasswordHasher {
 public:
  explicit Pbkdf2Hasher(uint32_t iterations = 600000) : iterations_(iterations) {}
  std::string hash(const std::string& password) const override;
  bool verify(const std::string& password, const std::string& stored) const override;
  std::string dummyHash() const override;

 private:
  uint32_t iterations_;
};

}  // namespace kc
