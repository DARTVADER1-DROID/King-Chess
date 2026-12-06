#include "util/json.hpp"

#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace kc {

const Json* Json::find(std::string_view key) const {
  if (!isObject()) return nullptr;
  for (const auto& [k, v] : members())
    if (k == key) return &v;
  return nullptr;
}

Json& Json::operator[](std::string_view key) {
  if (isNull()) v_ = Object{};
  auto& obj = std::get<Object>(v_);
  for (auto& [k, v] : obj)
    if (k == key) return v;
  obj.emplace_back(std::string(key), Json());
  return obj.back().second;
}

void Json::push(Json v) {
  if (isNull()) v_ = Array{};
  std::get<Array>(v_).push_back(std::move(v));
}

namespace {

void escapeInto(std::string& out, const std::string& s) {
  out.push_back('"');
  for (unsigned char c : s) {
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      case '\b': out += "\\b"; break;
      case '\f': out += "\\f"; break;
      default:
        if (c < 0x20) {
          char buf[8];
          std::snprintf(buf, sizeof buf, "\\u%04x", c);
          out += buf;
        } else {
          out.push_back(static_cast<char>(c));
        }
    }
  }
  out.push_back('"');
}

void dumpInto(std::string& out, const Json& j) {
  if (j.isNull()) out += "null";
  else if (j.isBool()) out += j.boolean() ? "true" : "false";
  else if (j.isInt()) out += std::to_string(j.integer());
  else if (j.isNumber()) {
    double d = j.number();
    if (!std::isfinite(d)) { out += "null"; return; }
    char buf[40];
    auto r = std::to_chars(buf, buf + sizeof buf, d);
    out.append(buf, r.ptr);
  } else if (j.isString()) escapeInto(out, j.str());
  else if (j.isArray()) {
    out.push_back('[');
    bool first = true;
    for (const auto& e : j.items()) {
      if (!first) out.push_back(',');
      first = false;
      dumpInto(out, e);
    }
    out.push_back(']');
  } else {
    out.push_back('{');
    bool first = true;
    for (const auto& [k, v] : j.members()) {
      if (!first) out.push_back(',');
      first = false;
      escapeInto(out, k);
      out.push_back(':');
      dumpInto(out, v);
    }
    out.push_back('}');
  }
}

class Parser {
 public:
  Parser(std::string_view t, int maxDepth) : t_(t), maxDepth_(maxDepth) {}

  Result<Json> run() {
    auto v = value(0);
    if (!v) return v;
    skipWs();
    if (i_ != t_.size()) return fail("trailing characters");
    return v;
  }

 private:
  std::string_view t_;
  size_t i_ = 0;
  int maxDepth_;

  Error err(const char* m) const { return makeError("INVALID_JSON", std::string(m) + " at offset " + std::to_string(i_)); }
  Result<Json> fail(const char* m) const { return err(m); }

  void skipWs() {
    while (i_ < t_.size() && (t_[i_] == ' ' || t_[i_] == '\t' || t_[i_] == '\n' || t_[i_] == '\r')) ++i_;
  }

  Result<Json> value(int depth) {
    if (depth > maxDepth_) return fail("nesting too deep");
    skipWs();
    if (i_ >= t_.size()) return fail("unexpected end");
    char c = t_[i_];
    if (c == '{') return object(depth);
    if (c == '[') return array(depth);
    if (c == '"') {
      auto s = string();
      if (!s) return s.error();
      return Json(std::move(s.value()));
    }
    if (c == 't') return literal("true", Json(true));
    if (c == 'f') return literal("false", Json(false));
    if (c == 'n') return literal("null", Json());
    if (c == '-' || (c >= '0' && c <= '9')) return number();
    return fail("unexpected character");
  }

  Result<Json> literal(std::string_view word, Json v) {
    if (t_.substr(i_, word.size()) != word) return fail("invalid literal");
    i_ += word.size();
    return v;
  }

  Result<Json> number() {
    size_t start = i_;
    if (t_[i_] == '-') ++i_;
    if (i_ >= t_.size()) return fail("invalid number");
    if (t_[i_] == '0') ++i_;
    else if (t_[i_] >= '1' && t_[i_] <= '9') { while (i_ < t_.size() && isdigit(static_cast<unsigned char>(t_[i_]))) ++i_; }
    else return fail("invalid number");
    bool isFloat = false;
    if (i_ < t_.size() && t_[i_] == '.') {
      isFloat = true; ++i_;
      if (i_ >= t_.size() || !isdigit(static_cast<unsigned char>(t_[i_]))) return fail("invalid number");
      while (i_ < t_.size() && isdigit(static_cast<unsigned char>(t_[i_]))) ++i_;
    }
    if (i_ < t_.size() && (t_[i_] == 'e' || t_[i_] == 'E')) {
      isFloat = true; ++i_;
      if (i_ < t_.size() && (t_[i_] == '+' || t_[i_] == '-')) ++i_;
      if (i_ >= t_.size() || !isdigit(static_cast<unsigned char>(t_[i_]))) return fail("invalid number");
      while (i_ < t_.size() && isdigit(static_cast<unsigned char>(t_[i_]))) ++i_;
    }
    std::string_view tok = t_.substr(start, i_ - start);
    if (!isFloat) {
      int64_t v = 0;
      auto r = std::from_chars(tok.data(), tok.data() + tok.size(), v);
      if (r.ec == std::errc() && r.ptr == tok.data() + tok.size()) return Json(v);
    }
    double d = std::strtod(std::string(tok).c_str(), nullptr);
    if (!std::isfinite(d)) return fail("number out of range");
    return Json(d);
  }

  static void appendUtf8(std::string& out, uint32_t cp) {
    if (cp < 0x80) out.push_back(static_cast<char>(cp));
    else if (cp < 0x800) { out.push_back(static_cast<char>(0xC0 | (cp >> 6))); out.push_back(static_cast<char>(0x80 | (cp & 0x3F))); }
    else if (cp < 0x10000) { out.push_back(static_cast<char>(0xE0 | (cp >> 12))); out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F))); out.push_back(static_cast<char>(0x80 | (cp & 0x3F))); }
    else { out.push_back(static_cast<char>(0xF0 | (cp >> 18))); out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F))); out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F))); out.push_back(static_cast<char>(0x80 | (cp & 0x3F))); }
  }

  bool hex4(uint32_t& out) {
    if (i_ + 4 > t_.size()) return false;
    out = 0;
    for (int k = 0; k < 4; ++k) {
      char c = t_[i_ + k];
      out <<= 4;
      if (c >= '0' && c <= '9') out |= static_cast<uint32_t>(c - '0');
      else if (c >= 'a' && c <= 'f') out |= static_cast<uint32_t>(c - 'a' + 10);
      else if (c >= 'A' && c <= 'F') out |= static_cast<uint32_t>(c - 'A' + 10);
      else return false;
    }
    i_ += 4;
    return true;
  }

  Result<std::string> string() {
    ++i_;  // opening quote
    std::string out;
    while (true) {
      if (i_ >= t_.size()) return err("unterminated string");
      unsigned char c = static_cast<unsigned char>(t_[i_++]);
      if (c == '"') return out;
      if (c < 0x20) return err("control character in string");
      if (c != '\\') { out.push_back(static_cast<char>(c)); continue; }
      if (i_ >= t_.size()) return err("bad escape");
      char e = t_[i_++];
      switch (e) {
        case '"': out.push_back('"'); break;
        case '\\': out.push_back('\\'); break;
        case '/': out.push_back('/'); break;
        case 'b': out.push_back('\b'); break;
        case 'f': out.push_back('\f'); break;
        case 'n': out.push_back('\n'); break;
        case 'r': out.push_back('\r'); break;
        case 't': out.push_back('\t'); break;
        case 'u': {
          uint32_t cp;
          if (!hex4(cp)) return err("bad unicode escape");
          if (cp >= 0xD800 && cp <= 0xDBFF) {
            if (t_.substr(i_, 2) != "\\u") return err("lone surrogate");
            i_ += 2;
            uint32_t lo;
            if (!hex4(lo) || lo < 0xDC00 || lo > 0xDFFF) return err("bad surrogate pair");
            cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
          } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
            return err("lone surrogate");
          }
          appendUtf8(out, cp);
          break;
        }
        default: return err("bad escape");
      }
    }
  }

  Result<Json> array(int depth) {
    ++i_;
    Json arr = Json::array();
    skipWs();
    if (i_ < t_.size() && t_[i_] == ']') { ++i_; return arr; }
    while (true) {
      auto v = value(depth + 1);
      if (!v) return v;
      arr.push(std::move(v.value()));
      skipWs();
      if (i_ >= t_.size()) return fail("unterminated array");
      if (t_[i_] == ',') { ++i_; continue; }
      if (t_[i_] == ']') { ++i_; return arr; }
      return fail("expected , or ]");
    }
  }

  Result<Json> object(int depth) {
    ++i_;
    Json obj = Json::object();
    skipWs();
    if (i_ < t_.size() && t_[i_] == '}') { ++i_; return obj; }
    while (true) {
      skipWs();
      if (i_ >= t_.size() || t_[i_] != '"') return fail("expected string key");
      auto k = string();
      if (!k) return k.error();
      skipWs();
      if (i_ >= t_.size() || t_[i_] != ':') return fail("expected :");
      ++i_;
      auto v = value(depth + 1);
      if (!v) return v;
      if (obj.find(k.value())) return fail("duplicate key");
      obj[k.value()] = std::move(v.value());
      skipWs();
      if (i_ >= t_.size()) return fail("unterminated object");
      if (t_[i_] == ',') { ++i_; continue; }
      if (t_[i_] == '}') { ++i_; return obj; }
      return fail("expected , or }");
    }
  }
};

}  // namespace

std::string Json::dump() const {
  std::string out;
  dumpInto(out, *this);
  return out;
}

Result<Json> Json::parse(std::string_view text, int maxDepth) { return Parser(text, maxDepth).run(); }

}  // namespace kc
