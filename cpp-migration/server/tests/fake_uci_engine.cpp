// Scriptable fake UCI engine for tests. Behaviour is selected with KC_FAKE_MODE:
//   normal         honours depth/movetime/stop
//   slow           ignores limits and searches until `stop`
//   ignore_stop    never answers `stop` (forces a kill)
//   crash_on_go    exits when asked to search
//   double_bestmove prints a stale second bestmove after every stop
//   silent_start   never answers `uci`
//   garbage        interleaves malformed lines
// KC_FAKE_LOG=<file> appends every received command. KC_FAKE_ELO_MIN overrides the Elo minimum,
// KC_FAKE_NO_ELO=1 removes the Elo options.
#include <poll.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <string>
#include <thread>

#include "domain/position.hpp"

using namespace kc;
using Clock = std::chrono::steady_clock;

static std::string g_buf;
static std::ofstream g_log;

static void out(const std::string& s) {
  std::string line = s + "\n";
  ssize_t w = write(1, line.data(), line.size());
  (void)w;
}

// Reads available input, appends complete lines to `lines`. Returns false on EOF.
static bool pump(int timeoutMs, std::vector<std::string>& lines) {
  pollfd p{0, POLLIN, 0};
  int r = poll(&p, 1, timeoutMs);
  if (r > 0 && (p.revents & (POLLIN | POLLHUP))) {
    char tmp[4096];
    ssize_t n = read(0, tmp, sizeof tmp);
    if (n <= 0) return false;
    g_buf.append(tmp, static_cast<size_t>(n));
  }
  size_t pos;
  while ((pos = g_buf.find('\n')) != std::string::npos) {
    lines.push_back(g_buf.substr(0, pos));
    g_buf.erase(0, pos + 1);
  }
  return true;
}

static std::string mode() { const char* m = std::getenv("KC_FAKE_MODE"); return m ? m : "normal"; }

static std::string pickMove(const Position& pos, size_t offset) {
  auto moves = pos.legalMoves();
  if (moves.empty()) return "";
  size_t h = std::hash<std::string>{}(pos.toFen());
  return moves[(h + offset) % moves.size()].uci();
}

int main() {
  if (const char* lf = std::getenv("KC_FAKE_LOG")) g_log.open(lf, std::ios::app);
  const std::string m = mode();
  std::string fen = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";
  int multipv = 1;
  std::vector<std::string> pending;

  while (true) {
    std::vector<std::string> lines = std::move(pending);
    pending.clear();
    if (lines.empty() && !pump(1000, lines)) return 0;
    for (size_t li = 0; li < lines.size(); ++li) {
      const std::string& line = lines[li];
      if (g_log.is_open()) { g_log << line << "\n"; g_log.flush(); }
      if (m == "garbage") { out("garbage ###"); out("info depth x score cp y"); out("info depth 3 score cp"); }
      if (line == "uci") {
        if (m == "silent_start") continue;
        out("id name FakeFish 1.0");
        out("option name Hash type spin default 16 min 1 max 33554432");
        out("option name Threads type spin default 1 min 1 max 1024");
        out("option name MultiPV type spin default 1 min 1 max 500");
        if (!std::getenv("KC_FAKE_NO_ELO")) {
          out("option name UCI_LimitStrength type check default false");
          const char* mn = std::getenv("KC_FAKE_ELO_MIN");
          out(std::string("option name UCI_Elo type spin default 3190 min ") + (mn ? mn : "1320") + " max 3190");
        }
        out("uciok");
      } else if (line == "isready") {
        out("readyok");
      } else if (line.rfind("setoption name MultiPV value ", 0) == 0) {
        multipv = std::atoi(line.c_str() + 29);
      } else if (line.rfind("position fen ", 0) == 0) {
        fen = line.substr(13);
      } else if (line == "quit") {
        return 0;
      } else if (line.rfind("go", 0) == 0) {
        if (m == "crash_on_go") return 3;
        int depth = 0, movetime = 0;
        size_t i = 2;
        while (i < line.size()) {
          while (i < line.size() && line[i] == ' ') ++i;
          size_t j = line.find(' ', i);
          std::string tok = line.substr(i, j == std::string::npos ? std::string::npos : j - i);
          i = j == std::string::npos ? line.size() : j;
          if (tok == "depth" || tok == "movetime") {
            while (i < line.size() && line[i] == ' ') ++i;
            size_t k = line.find(' ', i);
            int v = std::atoi(line.substr(i, k == std::string::npos ? std::string::npos : k - i).c_str());
            i = k == std::string::npos ? line.size() : k;
            (tok == "depth" ? depth : movetime) = v;
          }
        }
        if (m == "slow") { depth = 0; movetime = 0; }
        auto posr = Position::fromFen(fen);
        auto start = Clock::now();
        int d = 0;
        bool stopped = false;
        while (!stopped) {
          std::vector<std::string> in;
          if (!pump(20, in)) return 0;
          for (size_t k = 0; k < in.size(); ++k) {
            if (g_log.is_open()) { g_log << in[k] << "\n"; g_log.flush(); }
            if (in[k] == "stop") { stopped = true; if (m == "ignore_stop") stopped = false; }
            else if (in[k] == "isready") out("readyok");
            else if (in[k] == "quit") return 0;
            else pending.push_back(in[k]);
          }
          if (stopped) break;
          ++d;
          auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count();
          if (posr) {
            for (int k = 1; k <= multipv; ++k) {
              std::string mv = pickMove(posr.value(), static_cast<size_t>(k - 1));
              if (mv.empty()) continue;
              out("info depth " + std::to_string(d) + " seldepth " + std::to_string(d) + " multipv " + std::to_string(k) +
                  " score cp " + std::to_string(20 - 5 * k) + " nodes " + std::to_string(d * 1000) + " nps 50000 time " + std::to_string(ms) + " pv " + mv);
            }
            out("info depth " + std::to_string(d) + " currmove xx");
          }
          if (movetime > 0 && ms >= movetime) break;
          if (depth > 0 && d >= depth) break;
        }
        std::string best = posr ? pickMove(posr.value(), 0) : "";
        out(best.empty() ? "bestmove (none)" : "bestmove " + best);
        if (stopped && m == "double_bestmove") out(best.empty() ? "bestmove (none)" : "bestmove " + best);
      }
    }
  }
}
