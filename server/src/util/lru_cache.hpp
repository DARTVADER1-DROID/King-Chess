#pragma once
#include <cstdint>
#include <list>
#include <optional>
#include <unordered_map>
#include <utility>

namespace kc {

// LRU cache with per-entry TTL. Not thread-safe (owned by the event-loop thread).
template <class K, class V>
class LruCache {
 public:
  LruCache(size_t capacity, int64_t ttlMs) : cap_(capacity), ttl_(ttlMs) {}

  std::optional<V> get(const K& key, int64_t nowMs) {
    auto it = map_.find(key);
    if (it == map_.end()) return std::nullopt;
    if (nowMs - it->second->stored > ttl_) { list_.erase(it->second); map_.erase(it); return std::nullopt; }
    list_.splice(list_.begin(), list_, it->second);
    return it->second->value;
  }

  void put(const K& key, V value, int64_t nowMs) {
    if (cap_ == 0) return;
    auto it = map_.find(key);
    if (it != map_.end()) { list_.erase(it->second); map_.erase(it); }
    list_.push_front(Node{key, std::move(value), nowMs});
    map_[key] = list_.begin();
    while (map_.size() > cap_) {
      map_.erase(list_.back().key);
      list_.pop_back();
    }
  }

  size_t size() const { return map_.size(); }

 private:
  struct Node { K key; V value; int64_t stored; };
  size_t cap_;
  int64_t ttl_;
  std::list<Node> list_;
  std::unordered_map<K, typename std::list<Node>::iterator> map_;
};

}  // namespace kc
