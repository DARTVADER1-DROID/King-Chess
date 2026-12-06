#pragma once
// HTTP routes that are not part of the realtime protocol.
#include "application/analysis_service.hpp"
#include "application/engine_port.hpp"
#include "transport/server.hpp"
#include "util/metrics.hpp"

namespace kc {

void registerHealthRoutes(HttpWsServer& server, IEngineGateway* engine, Metrics* metrics);
// Compatibility endpoint (disabled unless configured). Session locks cannot apply here.
void registerAnalysisRoute(HttpWsServer& server, AnalysisService& analysis);
int httpStatusForError(const std::string& code);

}  // namespace kc
