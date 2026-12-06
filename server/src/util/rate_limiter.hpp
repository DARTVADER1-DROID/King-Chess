#pragma once
#include <algorithm>
#include <cstdint>
#include <string>
#include <unordered_map>

namespace kc {

class TokenBucket {
 public:
  TokenBucket(double capacity, double refillPerSec) : cap_(capacity), rate_(refillPerSec), tokens_(capacity) {}

  bool allow(int64_t nowMs, double cost = 1) {
    refill(nowMs);
    if (tokens_ >= cost) { tokens_ -= cost; return true; }
    return false;
  }
  int64_t retryAfterMs(int64_t nowMs, double cost = 1) {
    refill(nowMs);
    if (tokens_ >= cost) return 0;
    if (rate_ <= 0) return 60000;
    return static_cast<int64_t>((cost - tokens_) / rate_ * 1000.0) + 1;
  }
  double tokens() const { return tokens_; }

 private:
  void refill(int64_t nowMs) {
    if (last_ == INT64_MIN) last_ = nowMs;
    double dt = static_cast<double>(nowMs - last_) / 1000.0;
    if (dt > 0) tokens_ = std::min(cap_, tokens_ + dt * rate_);
    last_ = nowMs;
  }
  double cap_, rate_, tokens_;
  int64_t last_ = INT64_MIN;
};

// Per-key buckets with bounded memory (stale full buckets are swept).
class KeyedRateLimiter {
 public:
  KeyedRateLimiter(double capacity, double refillPerSec, size_t maxKeys = 100000)
      : cap_(capacity), rate_(refillPerSec), maxKeys_(maxKeys) {}

  bool allow(const std::string& key, int64_t nowMs, int64_t* retryAfterMs = nullptr) {
    auto it = buckets_.find(key);
    if (it == buckets_.end()) {
      if (buckets_.size() >= maxKeys_) sweep(nowMs);
      if (buckets_.size() >= maxKeys_) { if (retryAfterMs) *retryAfterMs = 1000; return false; }
      it = buckets_.emplace(key, Entry{TokenBucket(cap_, rate_), nowMs}).first;
    }
    it->second.lastUse = nowMs;
    bool ok = it->second.bucket.allow(nowMs);
    if (!ok && retryAfterMs) *retryAfterMs = it->second.bucket.retryAfterMs(nowMs);
    return ok;
  }

  void sweep(int64_t nowMs) {
    for (auto it = buckets_.begin(); it != buckets_.end();) {
      if (nowMs - it->second.lastUse > 10 * 60 * 1000) it = buckets_.erase(it);
      else ++it;
    }
  }
  size_t size() const { return buckets_.size(); }

 private:
  struct Entry { TokenBucket bucket; int64_t lastUse; };
  double cap_, rate_;
  size_t maxKeys_;
  std::unordered_map<std::string, Entry> buckets_;
};

}  // namespace kc
