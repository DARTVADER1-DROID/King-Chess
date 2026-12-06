#include "application/protocol_parser.hpp"

#include <functional>
#include <map>

#include "util/json.hpp"
#include "util/utf8.hpp"

namespace kc {
namespace {

Error bad(const std::string& why) { return makeError("INVALID_PAYLOAD", why); }

bool isIdChar(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_'; }

Result<std::string> idField(const Json& o, const char* key, size_t maxLen) {
  const Json* v = o.find(key);
  if (!v || !v->isString()) return bad(std::string(key) + " must be a string");
  const std::string& s = v->str();
  if (s.empty() || s.size() > maxLen) return bad(std::string(key) + " has an invalid length");
  for (char c : s) if (!isIdChar(c)) return bad(std::string(key) + " has invalid characters");
  return s;
}

Result<std::string> nameField(const Json& o, const char* key) {
  const Json* v = o.find(key);
  if (!v || !v->isString()) return bad(std::string(key) + " must be a string");
  std::string s = v->str();
  size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t");
  if (a == std::string::npos) return bad("name must not be empty");
  s = s.substr(a, b - a + 1);
  size_t cps = 0;
  if (!isValidUtf8(s, &cps)) return bad("name must be valid UTF-8");
  if (cps < 1 || cps > 24 || s.size() > 96) return bad("name must be 1 to 24 characters");
  for (unsigned char c : s) if (c < 0x20 || c == 0x7f) return bad("name contains control characters");
  return s;
}

Result<int> intField(const Json& o, const char* key, int lo, int hi, std::optional<int> def = std::nullopt) {
  const Json* v = o.find(key);
  if (!v || v->isNull()) {
    if (def) return *def;
    return bad(std::string(key) + " is required");
  }
  if (!v->isInt()) return bad(std::string(key) + " must be an integer");
  int64_t n = v->integer();
  if (n < lo || n > hi) return bad(std::string(key) + " must be between " + std::to_string(lo) + " and " + std::to_string(hi));
  return static_cast<int>(n);
}

Result<bool> boolField(const Json& o, const char* key) {
  const Json* v = o.find(key);
  if (!v || !v->isBool()) return bad(std::string(key) + " must be true or false");
  return v->boolean();
}

Result<Square> squareField(const Json& o, const char* key) {
  const Json* v = o.find(key);
  if (!v || !v->isString()) return bad(std::string(key) + " must be a square like e4");
  auto sq = parseSquare(v->str());
  if (!sq) return bad(std::string(key) + " must be a square like e4");
  return *sq;
}

using Parser = std::function<Result<Command>(const Json&)>;

template <class C>
Parser empty() { return [](const Json&) -> Result<Command> { return Command(C{}); }; }

Result<TimeControl> parseTimeControl(const Json& p) {
  const Json* tc = p.find("timeControl");
  if (!tc || tc->isNull()) return TimeControl{};
  if (!tc->isObject()) return bad("timeControl must be an object");
  auto base = intField(*tc, "baseSeconds", 0, 10800, 0);
  auto inc = intField(*tc, "incrementSeconds", 0, 180, 0);
  if (!base) return base.error();
  if (!inc) return inc.error();
  if (base.value() != 0 && base.value() < 15) return bad("baseSeconds must be 0 (untimed) or at least 15");
  if (base.value() == 0 && inc.value() != 0) return bad("an untimed game cannot have an increment");
  return TimeControl{static_cast<int64_t>(base.value()) * 1000, static_cast<int64_t>(inc.value()) * 1000};
}

const std::map<std::string, Parser>& table() {
  static const std::map<std::string, Parser> t = {
      {"session.hello", empty<HelloCmd>()},
      {"ping", empty<PingCmd>()},
      {"game.create",
       [](const Json& p) -> Result<Command> {
         CreateGameCmd c;
         auto name = nameField(p, "name");
         if (!name) return name.error();
         c.name = name.value();
         if (const Json* m = p.find("mode"); m && !m->isNull()) {
           if (!m->isString() || (m->str() != "online" && m->str() != "engine")) return bad("mode must be online or engine");
           c.mode = m->str() == "engine" ? RoomMode::Engine : RoomMode::Online;
         }
         if (const Json* col = p.find("color"); col && !col->isNull()) {
           if (!col->isString() || (col->str() != "white" && col->str() != "black" && col->str() != "random")) return bad("color must be white, black or random");
           c.colorPref = col->str();
         }
         auto tc = parseTimeControl(p);
         if (!tc) return tc.error();
         c.timeControl = tc.value();
         if (const Json* e = p.find("engine"); e && !e->isNull()) {
           if (!e->isObject()) return bad("engine must be an object");
           if (const Json* elo = e->find("elo"); elo && !elo->isNull()) {
             auto v = intField(*e, "elo", 100, 5000);
             if (!v) return v.error();
             c.elo = v.value();
           }
         }
         return Command(c);
       }},
      {"game.join",
       [](const Json& p) -> Result<Command> {
         auto id = idField(p, "gameId", 64);
         auto name = nameField(p, "name");
         if (!id) return id.error();
         if (!name) return name.error();
         return Command(JoinGameCmd{id.value(), name.value()});
       }},
      {"game.resume",
       [](const Json& p) -> Result<Command> {
         auto id = idField(p, "gameId", 64);
         auto tok = idField(p, "seatToken", 128);
         auto seen = intField(p, "lastSeenPly", 0, 100000, 0);
         if (!id) return id.error();
         if (!tok) return tok.error();
         if (!seen) return seen.error();
         return Command(ResumeCmd{id.value(), tok.value(), seen.value()});
       }},
      {"game.move",
       [](const Json& p) -> Result<Command> {
         auto id = idField(p, "gameId", 64);
         auto ply = intField(p, "expectedPly", 0, 100000);
         auto from = squareField(p, "from");
         auto to = squareField(p, "to");
         if (!id) return id.error();
         if (!ply) return ply.error();
         if (!from) return from.error();
         if (!to) return to.error();
         MoveCmd m{id.value(), ply.value(), from.value(), to.value(), PieceType::None};
         if (const Json* pr = p.find("promotion"); pr && !pr->isNull()) {
           if (!pr->isString() || pr->str().size() != 1) return bad("promotion must be one of q, r, b, n");
           switch (pr->str()[0]) {
             case 'q': m.promotion = PieceType::Queen; break;
             case 'r': m.promotion = PieceType::Rook; break;
             case 'b': m.promotion = PieceType::Bishop; break;
             case 'n': m.promotion = PieceType::Knight; break;
             default: return bad("promotion must be one of q, r, b, n");
           }
         }
         return Command(m);
       }},
      {"game.resign", empty<ResignCmd>()},
      {"game.draw.offer", empty<OfferDrawCmd>()},
      {"game.draw.respond",
       [](const Json& p) -> Result<Command> {
         auto a = boolField(p, "accept");
         if (!a) return a.error();
         return Command(RespondDrawCmd{a.value()});
       }},
      {"game.draw.claim", empty<ClaimDrawCmd>()},
      {"game.rematch.offer", empty<OfferRematchCmd>()},
      {"game.rematch.respond",
       [](const Json& p) -> Result<Command> {
         auto a = boolField(p, "accept");
         if (!a) return a.error();
         return Command(RespondRematchCmd{a.value()});
       }},
      {"game.takeback", empty<TakebackCmd>()},
      {"game.leave", empty<LeaveCmd>()},
      {"game.engine.retry", empty<EngineRetryCmd>()},
      {"analysis.request",
       [](const Json& p) -> Result<Command> {
         const Json* f = p.find("fen");
         if (!f || !f->isString() || f->str().empty() || f->str().size() > 128) return bad("fen must be a string of at most 128 characters");
         AnalysisCmd a;
         a.fen = f->str();
         auto depth = intField(p, "depth", 1, 64, 0);
         auto mpv = intField(p, "multiPv", 1, 10, 1);
         if (!depth) return depth.error();
         if (!mpv) return mpv.error();
         a.depth = depth.value();
         a.multiPv = mpv.value();
         if (const Json* e = p.find("elo"); e && !e->isNull()) {
           auto v = intField(p, "elo", 100, 5000);
           if (!v) return v.error();
           a.elo = v.value();
         }
         return Command(a);
       }},
      {"analysis.cancel", empty<AnalysisCancelCmd>()},
  };
  return t;
}

}  // namespace

Result<ParsedMessage> parseClientMessage(std::string_view text, std::string* reqIdOut) {
  auto j = Json::parse(text, 8);
  if (!j) return j.error();
  const Json& m = j.value();
  if (!m.isObject()) return makeError("INVALID_MESSAGE", "a message must be a JSON object");
  ParsedMessage out;
  if (const Json* id = m.find("id")) {
    if (!id->isString() || id->str().size() > 64) return makeError("INVALID_MESSAGE", "id must be a string of at most 64 characters");
    out.reqId = id->str();
    if (reqIdOut) *reqIdOut = out.reqId;
  }
  const Json* v = m.find("v");
  if (!v || !v->isInt()) return makeError("INVALID_MESSAGE", "v is required");
  if (v->integer() != 1) return makeError("UNSUPPORTED_VERSION", "this server speaks protocol version 1");
  const Json* t = m.find("type");
  if (!t || !t->isString() || t->str().size() > 64) return makeError("INVALID_MESSAGE", "type is required");
  out.type = t->str();
  auto it = table().find(out.type);
  if (it == table().end()) return makeError("UNKNOWN_TYPE", "unknown message type");
  static const Json kEmpty = Json::object();
  const Json* p = m.find("payload");
  if (p && !p->isObject() && !p->isNull()) return makeError("INVALID_MESSAGE", "payload must be an object");
  auto cmd = it->second(p && p->isObject() ? *p : kEmpty);
  if (!cmd) return cmd.error();
  out.cmd = std::move(cmd.value());
  return out;
}

}  // namespace kc
