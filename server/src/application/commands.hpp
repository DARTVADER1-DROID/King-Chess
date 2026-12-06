#pragma once
// Validated command DTOs produced by the protocol parser and consumed by the services.
#include <optional>
#include <string>

#include "domain/game_clock.hpp"
#include "domain/types.hpp"

namespace kc {

enum class RoomMode { Online, Engine };

struct CreateGameCmd {
  std::string name;
  RoomMode mode = RoomMode::Online;
  std::string colorPref = "white";  // white | black | random
  TimeControl timeControl;
  std::optional<int> elo;           // engine rooms
};
struct JoinGameCmd { std::string gameId; std::string name; };
struct ResumeCmd { std::string gameId; std::string seatToken; int lastSeenPly = 0; };
struct MoveCmd {
  std::string gameId;
  int expectedPly = 0;
  Square from = 0;
  Square to = 0;
  PieceType promotion = PieceType::None;
};

struct AnalysisCmd {
  std::string fen;
  int depth = 0;       // 0 = server default
  int multiPv = 1;
  std::optional<int> elo;
};

}  // namespace kc
