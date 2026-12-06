#pragma once
// Strict parsing and validation of client messages (protocol v1) into typed commands.
#include <string>
#include <string_view>
#include <variant>

#include "application/commands.hpp"
#include "util/result.hpp"

namespace kc {

struct HelloCmd {};
struct PingCmd {};
struct ResignCmd {};
struct OfferDrawCmd {};
struct RespondDrawCmd { bool accept = false; };
struct ClaimDrawCmd {};
struct OfferRematchCmd {};
struct RespondRematchCmd { bool accept = false; };
struct TakebackCmd {};
struct LeaveCmd {};
struct EngineRetryCmd {};
struct AnalysisCancelCmd {};

using Command = std::variant<HelloCmd, PingCmd, CreateGameCmd, JoinGameCmd, ResumeCmd, MoveCmd, ResignCmd, OfferDrawCmd,
                             RespondDrawCmd, ClaimDrawCmd, OfferRematchCmd, RespondRematchCmd, TakebackCmd, LeaveCmd,
                             EngineRetryCmd, AnalysisCmd, AnalysisCancelCmd>;

struct ParsedMessage {
  std::string reqId;
  std::string type;
  Command cmd;
};

// Error codes: INVALID_JSON, INVALID_MESSAGE, UNSUPPORTED_VERSION, UNKNOWN_TYPE, INVALID_PAYLOAD
// (the request id, when readable, is returned through reqIdOut so errors can echo it).
Result<ParsedMessage> parseClientMessage(std::string_view text, std::string* reqIdOut = nullptr);

}  // namespace kc
