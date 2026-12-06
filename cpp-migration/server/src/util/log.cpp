#include "util/log.hpp"

#include <chrono>
#include <cstdio>
#include <ctime>
#include <mutex>

namespace kc {
namespace {
std::mutex g_mu;
LogLevel g_level = LogLevel::Info;
std::function<void(const std::string&)> g_sink;
const char* name(LogLevel l) {
  switch (l) {
    case LogLevel::Debug: return "debug";
    case LogLevel::Info: return "info";
    case LogLevel::Warn: return "warn";
    default: return "error";
  }
}
}  // namespace

void Log::setLevel(LogLevel l) { std::lock_guard<std::mutex> g(g_mu); g_level = l; }
LogLevel Log::level() { std::lock_guard<std::mutex> g(g_mu); return g_level; }
void Log::setSink(std::function<void(const std::string&)> s) { std::lock_guard<std::mutex> g(g_mu); g_sink = std::move(s); }

bool Log::parseLevel(std::string_view s, LogLevel& out) {
  if (s == "debug") out = LogLevel::Debug;
  else if (s == "info") out = LogLevel::Info;
  else if (s == "warn") out = LogLevel::Warn;
  else if (s == "error") out = LogLevel::Error;
  else if (s == "off") out = LogLevel::Off;
  else return false;
  return true;
}

void Log::write(LogLevel l, std::string_view msg, Fields fields) {
  std::lock_guard<std::mutex> g(g_mu);
  if (l < g_level) return;
  auto now = std::chrono::system_clock::now();
  auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();
  std::time_t secs = static_cast<std::time_t>(ms / 1000);
  std::tm tm{};
  gmtime_r(&secs, &tm);
  char ts[80];
  std::snprintf(ts, sizeof ts, "%04d-%02d-%02dT%02d:%02d:%02d.%03lldZ", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
                tm.tm_hour, tm.tm_min, tm.tm_sec, static_cast<long long>(ms % 1000));
  Json j = Json::object();
  j["ts"] = std::string(ts);
  j["level"] = name(l);
  j["msg"] = std::string(msg);
  for (const auto& [k, v] : fields) j[k] = v;
  std::string line = j.dump();
  if (g_sink) { g_sink(line); return; }
  line.push_back('\n');
  std::fwrite(line.data(), 1, line.size(), stderr);
}

}  // namespace kc
