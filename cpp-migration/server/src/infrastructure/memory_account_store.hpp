#pragma once
// In-memory adapters for the accounts ports (development and tests).
#include <map>
#include <unordered_map>

#include "application/account_ports.hpp"

namespace kc {

class MemoryPlayerRepository final : public IPlayerRepository {
 public:
  Result<Player> create(Player p) override {
    for (auto& [id, q] : byId_) {
      if (q.email == p.email) return makeError("EMAIL_TAKEN", "an account with that email already exists");
      if (lowerEq(q.username, p.username)) return makeError("USERNAME_TAKEN", "that username is taken");
    }
    byId_[p.id] = p;
    return p;
  }
  std::optional<Player> findByEmail(const std::string& email) override {
    for (auto& [id, q] : byId_) if (q.email == email) return q;
    return std::nullopt;
  }
  std::optional<Player> findById(const std::string& id) override {
    auto it = byId_.find(id);
    return it == byId_.end() ? std::nullopt : std::optional<Player>(it->second);
  }
  bool remove(const std::string& id) override { return byId_.erase(id) > 0; }

 private:
  static bool lowerEq(std::string a, std::string b) {
    for (auto& c : a) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    for (auto& c : b) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return a == b;
  }
  std::map<std::string, Player> byId_;
};

class MemorySessionStore final : public ISessionStore {
 public:
  void put(SessionRecord s) override { map_[s.tokenHash] = std::move(s); }
  std::optional<SessionRecord> find(const std::string& h) override {
    auto it = map_.find(h);
    return it == map_.end() ? std::nullopt : std::optional<SessionRecord>(it->second);
  }
  void erase(const std::string& h) override { map_.erase(h); }
  void eraseAllFor(const std::string& playerId) override {
    for (auto it = map_.begin(); it != map_.end();) it = it->second.playerId == playerId ? map_.erase(it) : std::next(it);
  }
  size_t purgeExpired(int64_t nowMs) override {
    size_t n = 0;
    for (auto it = map_.begin(); it != map_.end();) {
      if (it->second.expiresAtMs <= nowMs) { it = map_.erase(it); ++n; } else ++it;
    }
    return n;
  }
  size_t size() const { return map_.size(); }

 private:
  std::unordered_map<std::string, SessionRecord> map_;
};

}  // namespace kc
