#pragma once
// Orchestrates rooms: seats and resume, draw negotiation, clocks, abandonment, rematch,
// engine opponents, TTLs and limits. Talks to the outside world only through ports.
#include <memory>
#include <unordered_map>

#include "application/commands.hpp"
#include "application/engine_port.hpp"
#include "application/ports.hpp"
#include "application/room.hpp"
#include "util/clock.hpp"
#include "util/metrics.hpp"

namespace kc {

struct RoomLimits {
  int graceMs = 60000;
  int finishedTtlMs = 600000;
  int waitingTtlMs = 900000;
  int maxRooms = 5000;
  int maxOpenRoomsPerIp = 5;
  int drawCooldownMs = 30000;
  int maxDrawOffers = 3;
  int engineRetries = 3;
};

// How long the engine thinks per move, by requested strength. Values are starting points that
// should be calibrated against the deployed engine build.
struct EngineBudget {
  std::vector<std::pair<int, int>> byElo = {{1500, 150}, {1900, 250}, {2300, 400}, {2800, 700}};
  int defaultMs = 1000;
  int softMarginMs = 1500;
  int movetimeFor(std::optional<int> elo) const {
    if (!elo) return defaultMs;
    for (auto& [maxElo, ms] : byElo) if (*elo <= maxElo) return ms;
    return defaultMs;
  }
};

struct RoomServiceDeps {
  IClock& clock;
  ITimerService& timers;
  IEventPublisher& events;
  IRandom& random;
  IEngineGateway* engine = nullptr;
  Metrics* metrics = nullptr;
};

struct Ctx {
  ConnectionId conn = 0;
  std::string reqId;
};

class RoomService final : public IEngineAccessPolicy {
 public:
  RoomService(RoomServiceDeps deps, RoomLimits limits, EngineBudget budget = {});

  void onConnected(ConnectionId conn, const std::string& ip);
  void onDisconnected(ConnectionId conn);

  void createGame(const Ctx& c, const CreateGameCmd& cmd);
  void joinGame(const Ctx& c, const JoinGameCmd& cmd);
  void resumeGame(const Ctx& c, const ResumeCmd& cmd);
  void move(const Ctx& c, const MoveCmd& cmd);
  void resign(const Ctx& c);
  void offerDraw(const Ctx& c);
  void respondDraw(const Ctx& c, bool accept);
  void claimDraw(const Ctx& c);
  void offerRematch(const Ctx& c);
  void respondRematch(const Ctx& c, bool accept);
  void takeback(const Ctx& c);
  void engineRetry(const Ctx& c);
  void leave(const Ctx& c);

  void sweep();     // TTLs: waiting rooms, finished rooms
  void shutdown();  // tell everyone, drop timers

  bool engineAccessAllowed(ConnectionId conn) const override;

  size_t roomCount() const { return rooms_.size(); }
  size_t roomCount(RoomState s) const;
  const Room* findRoom(const std::string& id) const;
  bool isBound(ConnectionId conn) const { return bindings_.count(conn) != 0; }

 private:
  struct Binding { std::string roomId; Color color; };

  Room* roomOf(ConnectionId conn, Color* color = nullptr);
  void fail(const Ctx& c, const Error& e);
  void reply(const Ctx& c, const char* type, Json payload);
  void sendTo(const Seat& s, Json message);
  void broadcast(const Room& r, const char* type, Json payload);
  void broadcastExcept(const Room& r, Color skip, const char* type, Json payload);
  Json snapshotFor(const Room& r, std::optional<Color> viewer) const;
  void sendSnapshot(const Room& r, Color to, const char* type, const std::string& reqId);

  std::unique_ptr<Seat> makeSeat(const std::string& name, Color color, std::string& tokenOut);
  Room* newRoom(RoomMode mode, const TimeControl& tc, const std::string& ip);
  void bind(ConnectionId conn, const std::string& roomId, Color color);
  void unbind(ConnectionId conn);
  void eraseRoom(const std::string& id);

  void startPlay(Room& r);
  void armFlagTimer(Room& r);
  void onFlagTimer(const std::string& roomId);
  void armGrace(Room& r, Color c);
  void onGraceExpired(const std::string& roomId, Color c);

  Result<MoveRecord> applyMove(Room& r, Color mover, Move m, const char* by);
  void finishRoom(Room& r, FinishReason reason, GameResult result);
  void abortRoom(const std::string& roomId, const char* reason);
  void closeAccounting(Room& r);

  void scheduleEngineMove(Room& r);
  void onEngineResult(const std::string& roomId, uint64_t gen, Result<SearchResult> res);
  void cancelEngine(Room& r);

  RoomServiceDeps d_;
  RoomLimits limits_;
  EngineBudget budget_;
  std::unordered_map<std::string, std::unique_ptr<Room>> rooms_;
  std::unordered_map<ConnectionId, Binding> bindings_;
  std::unordered_map<ConnectionId, std::string> connIp_;
  std::unordered_map<std::string, int> openByIp_;
};

}  // namespace kc
