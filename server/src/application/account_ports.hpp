#pragma once
// Ports for the optional accounts module (disabled by default).
#include <functional>
#include <optional>
#include <string>

#include "util/result.hpp"

namespace kc {

struct Player {
  std::string id;
  std::string username;
  std::string email;  // stored lower-case
  std::string passwordHash;
  int64_t createdAtMs = 0;
};

struct SessionRecord {
  std::string tokenHash;  // sha256 of the cookie token; the token itself is never stored
  std::string csrfToken;
  std::string playerId;
  int64_t createdAtMs = 0;
  int64_t expiresAtMs = 0;
};

class IPlayerRepository {
 public:
  virtual ~IPlayerRepository() = default;
  virtual Result<Player> create(Player p) = 0;  // EMAIL_TAKEN, USERNAME_TAKEN
  virtual std::optional<Player> findByEmail(const std::string& email) = 0;
  virtual std::optional<Player> findById(const std::string& id) = 0;
  virtual bool remove(const std::string& id) = 0;
};

class ISessionStore {
 public:
  virtual ~ISessionStore() = default;
  virtual void put(SessionRecord s) = 0;
  virtual std::optional<SessionRecord> find(const std::string& tokenHash) = 0;
  virtual void erase(const std::string& tokenHash) = 0;
  virtual void eraseAllFor(const std::string& playerId) = 0;
  virtual size_t purgeExpired(int64_t nowMs) = 0;
};

// Pure, thread-safe: called from worker threads.
class IPasswordHasher {
 public:
  virtual ~IPasswordHasher() = default;
  virtual std::string hash(const std::string& password) const = 0;
  virtual bool verify(const std::string& password, const std::string& stored) const = 0;
  virtual std::string dummyHash() const = 0;  // verified against when the account does not exist
};

// Runs CPU-heavy work off the event loop. submit() returns false when the queue is full.
class IWorkQueue {
 public:
  virtual ~IWorkQueue() = default;
  virtual bool submit(std::function<void()> job) = 0;
};

}  // namespace kc
