#pragma once
// Structured JSON-lines logger with a replaceable sink.
#include <functional>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>

#include "util/json.hpp"

namespace kc {

enum class LogLevel { Debug = 0, Info = 1, Warn = 2, Error = 3, Off = 4 };

class Log {
 public:
  using Fields = std::initializer_list<std::pair<const char*, Json>>;
  static void setLevel(LogLevel l);
  static LogLevel level();
  static void setSink(std::function<void(const std::string&)> sink);  // nullptr restores stderr
  static void write(LogLevel l, std::string_view msg, Fields fields = {});
  static void debug(std::string_view m, Fields f = {}) { write(LogLevel::Debug, m, f); }
  static void info(std::string_view m, Fields f = {}) { write(LogLevel::Info, m, f); }
  static void warn(std::string_view m, Fields f = {}) { write(LogLevel::Warn, m, f); }
  static void error(std::string_view m, Fields f = {}) { write(LogLevel::Error, m, f); }
  static bool parseLevel(std::string_view s, LogLevel& out);
};

}  // namespace kc
