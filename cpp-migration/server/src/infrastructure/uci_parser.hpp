#pragma once
// Single-pass UCI line tokenizer. No regex, no allocation beyond the result fields.
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "application/engine_port.hpp"

namespace kc {

struct UciInfo {
  std::optional<int> depth;
  int multipv = 1;
  std::optional<EngineScore> score;
  bool scoreIsBound = false;  // lowerbound / upperbound: not an exact score
  int64_t nodes = 0;
  int64_t timeMs = 0;
  std::vector<std::string> pv;
};

struct UciOption {
  std::string name;
  std::string type;
  std::optional<int64_t> min, max;
};

// Returns nullopt for non-"info" lines and for "info string ..." lines.
std::optional<UciInfo> parseUciInfo(std::string_view line);
std::optional<UciOption> parseUciOption(std::string_view line);
// "bestmove e2e4 ponder e7e5" -> "e2e4"; "bestmove (none)" -> "" (present but empty). nullopt if not bestmove.
std::optional<std::string> parseBestmove(std::string_view line);

}  // namespace kc
