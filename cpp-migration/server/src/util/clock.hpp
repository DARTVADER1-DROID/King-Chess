#pragma once
#include <chrono>
#include <cstdint>
#include <string>

#include "util/crypto.hpp"

namespace kc {

// Monotonic and wall clocks behind an interface so time is injectable in tests.
class IClock {
 public:
  virtual ~IClock() = default;
  virtual int64_t nowMs() const = 0;      // monotonic, arbitrary epoch
  virtual int64_t unixMs() const = 0;     // wall clock
};

class SystemClock final : public IClock {
 public:
  int64_t nowMs() const override {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
  }
  int64_t unixMs() const override {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
  }
};

// Identifier and randomness source (ids, secret tokens, coin flips).
class IRandom {
 public:
  virtual ~IRandom() = default;
  virtual std::string newId() = 0;
  virtual std::string newToken() = 0;
  virtual bool coinFlip() = 0;
};

class SystemRandom final : public IRandom {
 public:
  std::string newId() override { return crypto::uuid4(); }
  std::string newToken() override { return crypto::randomToken(32); }
  bool coinFlip() override {
    unsigned char b;
    crypto::randomBytes(&b, 1);
    return (b & 1) != 0;
  }
};

}  // namespace kc
