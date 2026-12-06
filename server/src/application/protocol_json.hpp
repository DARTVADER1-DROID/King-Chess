#pragma once
// Builders for server-to-client messages (protocol v1).
#include <optional>
#include <string>

#include "application/room.hpp"
#include "util/json.hpp"

namespace kc::proto {

constexpr int kVersion = 1;

Json envelope(const std::string& type, const std::string& reqId, Json payload);
Json errorMessage(const std::string& reqId, const Error& e);
Json clocksJson(const Room& r, int64_t nowMs, int64_t unixMs);
Json snapshotJson(const Room& r, std::optional<Color> viewer, int64_t nowMs, int64_t unixMs);
Json moveAppliedJson(const Room& r, const MoveRecord& rec, const char* by, int64_t nowMs, int64_t unixMs);
Json finishedJson(const Room& r, int64_t nowMs, int64_t unixMs);

}  // namespace kc::proto

#include "application/engine_port.hpp"
namespace kc::proto {
Json analysisResultJson(const std::string& fen, const SearchResult& r);
}  // namespace kc::proto
