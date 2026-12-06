#pragma once
// Minimal Prometheus-text metrics registry. Keys may embed labels: name{label="v"}.
#include <map>
#include <mutex>
#include <string>

namespace kc {

class Metrics {
 public:
  void inc(const std::string& key, double by = 1) { std::lock_guard<std::mutex> g(mu_); values_[key] += by; }
  void set(const std::string& key, double v) { std::lock_guard<std::mutex> g(mu_); values_[key] = v; }
  void observe(const std::string& name, double v) {
    std::lock_guard<std::mutex> g(mu_);
    values_[name + "_sum"] += v;
    values_[name + "_count"] += 1;
  }
  double get(const std::string& key) const {
    std::lock_guard<std::mutex> g(mu_);
    auto it = values_.find(key);
    return it == values_.end() ? 0 : it->second;
  }
  std::string render() const {
    std::lock_guard<std::mutex> g(mu_);
    std::string out;
    for (const auto& [k, v] : values_) {
      out += k;
      out.push_back(' ');
      char buf[40];
      std::snprintf(buf, sizeof buf, "%.10g", v);
      out += buf;
      out.push_back('\n');
    }
    return out;
  }

 private:
  mutable std::mutex mu_;
  std::map<std::string, double> values_;
};

}  // namespace kc
