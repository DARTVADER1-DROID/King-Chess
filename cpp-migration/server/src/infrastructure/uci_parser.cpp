#include "infrastructure/uci_parser.hpp"

#include <charconv>

namespace kc {
namespace {

class Tokens {
 public:
  explicit Tokens(std::string_view s) : s_(s) {}
  bool next(std::string_view& out) {
    while (i_ < s_.size() && (s_[i_] == ' ' || s_[i_] == '\t' || s_[i_] == '\r')) ++i_;
    if (i_ >= s_.size()) return false;
    size_t j = i_;
    while (j < s_.size() && s_[j] != ' ' && s_[j] != '\t' && s_[j] != '\r') ++j;
    out = s_.substr(i_, j - i_);
    i_ = j;
    return true;
  }

 private:
  std::string_view s_;
  size_t i_ = 0;
};

bool toInt64(std::string_view t, int64_t& out) {
  auto r = std::from_chars(t.data(), t.data() + t.size(), out);
  return r.ec == std::errc() && r.ptr == t.data() + t.size();
}

bool looksLikeMove(std::string_view t) { return t.size() >= 4 && t.size() <= 5 && t[0] >= 'a' && t[0] <= 'h' && t[1] >= '1' && t[1] <= '8'; }

}  // namespace

std::optional<UciInfo> parseUciInfo(std::string_view line) {
  Tokens tk(line);
  std::string_view t;
  if (!tk.next(t) || t != "info") return std::nullopt;
  UciInfo info;
  bool any = false;
  while (tk.next(t)) {
    int64_t v = 0;
    if (t == "string") return std::nullopt;
    if (t == "depth") {
      if (!tk.next(t) || !toInt64(t, v)) return std::nullopt;
      info.depth = static_cast<int>(v);
      any = true;
    } else if (t == "multipv") {
      if (!tk.next(t) || !toInt64(t, v) || v < 1 || v > 500) return std::nullopt;
      info.multipv = static_cast<int>(v);
    } else if (t == "nodes") {
      if (!tk.next(t) || !toInt64(t, v)) return std::nullopt;
      info.nodes = v;
    } else if (t == "time") {
      if (!tk.next(t) || !toInt64(t, v)) return std::nullopt;
      info.timeMs = v;
    } else if (t == "score") {
      std::string_view kind, val;
      if (!tk.next(kind) || !tk.next(val) || !toInt64(val, v)) return std::nullopt;
      EngineScore s;
      if (kind == "cp") s.kind = EngineScore::Kind::Centipawns;
      else if (kind == "mate") s.kind = EngineScore::Kind::Mate;
      else return std::nullopt;
      s.value = static_cast<int>(v);
      info.score = s;
      any = true;
    } else if (t == "lowerbound" || t == "upperbound") {
      info.scoreIsBound = true;
    } else if (t == "pv") {
      while (tk.next(t)) {
        if (!looksLikeMove(t)) break;
        info.pv.emplace_back(t);
      }
      any = true;
      break;
    }
  }
  if (!any) return std::nullopt;
  return info;
}

std::optional<UciOption> parseUciOption(std::string_view line) {
  Tokens tk(line);
  std::string_view t;
  if (!tk.next(t) || t != "option" || !tk.next(t) || t != "name") return std::nullopt;
  UciOption o;
  while (tk.next(t)) {
    if (t == "type") break;
    if (!o.name.empty()) o.name.push_back(' ');
    o.name.append(t);
  }
  if (!tk.next(t)) return std::nullopt;
  o.type = std::string(t);
  while (tk.next(t)) {
    int64_t v = 0;
    if (t == "min") { if (tk.next(t) && toInt64(t, v)) o.min = v; }
    else if (t == "max") { if (tk.next(t) && toInt64(t, v)) o.max = v; }
  }
  if (o.name.empty()) return std::nullopt;
  return o;
}

std::optional<std::string> parseBestmove(std::string_view line) {
  Tokens tk(line);
  std::string_view t;
  if (!tk.next(t) || t != "bestmove") return std::nullopt;
  if (!tk.next(t)) return std::string();
  if (t == "(none)" || t == "0000" || !looksLikeMove(t)) return std::string();
  return std::string(t);
}

}  // namespace kc
