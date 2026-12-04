# Architecture and code review

This document describes the implementation on `refactor/analysis-engine-modularity`. It is a code-level guide, not a claim that every production scenario has been load-tested.

## System overview

```text
Browser (React + Vite, CSR)
  ├── HTTP POST /api/analysis ──> Fastify
  │                                └── AnalysisService
  │                                     └── ChessEngine port
  │                                          └── UciStockfishEngine
  │                                               └── Stockfish process (UCI)
  │
  └── Socket.IO commands ───────> GameRoomService
                                   └── ChessGame
                                        └── chess.js position/rules
                                     └── authoritative room snapshots
```

The browser owns presentation and local/AI game interaction. For online games, the server owns the canonical position and validates submitted moves. Shared TypeScript interfaces in `packages/shared` describe the HTTP and Socket.IO payloads.

## Module boundaries

| Module | Responsibility |
|---|---|
| `apps/web/src/App.tsx` | Application composition, route/workspace orchestration, canonical local/AI session integration and UI intent handling. |
| `apps/web/src/components/ChessBoard.tsx` | Presentational board snapshot renderer; emits square and variation-preview intents without owning chess rules or canonical state. |
| `apps/web/src/components/AnalysisWorkspace.tsx` | Presents engine analysis results, depth controls, candidate lines, scores and search statistics; no fetch or transport ownership. |
| `apps/web/src/components/VariationPreview.tsx` | Controls non-destructive stepping through an analysis line; never commits moves to a game session. |
| `apps/web/src/components/MoveHistory.tsx` | Semantic, read-only rendering of the current game move list. |
| `apps/web/src/components/GameWorkspace.tsx` | Shared player strips, game action bar and status presentation. |
| `apps/web/src/components/OnlineWorkspace.tsx` | Multiplayer lobby and room presentation; commands are injected as callbacks, with Socket.IO owned by the multiplayer hook. |
| `apps/web/src/components/PlayerSettings.tsx` | Controlled player-preference presentation; App owns preference state and local-storage persistence. |
| `apps/web/src/hooks/useMultiplayerGame.ts` | Socket.IO client lifecycle, event listeners and multiplayer commands. |
| `apps/web/src/lib/api.ts` | Resolves the configured API base URL. |
| `apps/server/src/domain/chess/ChessGame.ts` | Canonical chess position, legal moves, FEN/PGN and game status. |
| `apps/server/src/application/games/GameRoomService.ts` | Room creation/joining, player seats, commands, draw/resign and snapshot broadcasting. |
| `apps/server/src/analysis/AnalysisService.ts` | Validates FEN/depth and coordinates analysis use cases. |
| `apps/server/src/analysis/engine/EnginePort.ts` | Engine abstraction consumed by the analysis service. |
| `apps/server/src/infrastructure/engine/UciStockfishEngine.ts` | Starts and controls the Stockfish child process using UCI. |
| `apps/server/src/transport/http` | Fastify HTTP route adapters. |
| `apps/server/src/transport/socket` | Socket.IO event registration. |
| `packages/shared/src/index.ts` | Shared request, response and event contracts. |

The intended dependency direction is transport → application/domain. The chess domain does not depend on Fastify or Socket.IO. The analysis service depends on an engine interface; Stockfish is an infrastructure adapter.

The legacy `apps/server/src/game` modules are compatibility re-exports; new code should use the domain/application paths.

## Frontend preferences and interaction accessibility

- Player display name, default AI side, default Stockfish strength, position-analysis visibility and evaluation-bar visibility are controlled by App state and persisted in browser local storage.
- `PlayerSettings` is a controlled presentation component; it does not read or write storage directly.
- Preference switches expose accessible names, descriptions and current state through native button switch semantics.
- AI side and strength choices expose selected state with `aria-pressed` and labelled control groups.
- Keyboard focus remains visible on buttons, text inputs, selects and switches. Reduced-motion preferences are respected without changing application behavior.
- Settings changes retain the existing storage keys and meanings; no account, cloud profile, new preference schema or server contract is introduced.

## Game modes and rules

### AI

The client maintains the interactive game position and requests an AI move from the server-side Stockfish engine. The player can select White or Black; when the player chooses Black, the AI makes the opening move. Beginner presets use Stockfish Skill Level 0–12 (not an Elo claim); the stronger presets retain the UCI Elo limiter. All AI presets select a bounded per-move time budget (150–2500 ms). AI requests use one MultiPV line and `go movetime`; manual analysis remains depth-based and retains its existing candidate-line behavior. These time budgets are responsiveness targets, not calibrated Elo guarantees.

### Local

Two people play on the same browser/device. Moves are handled locally using chess.js.

### Online

- The first player creates a room and is assigned White.
- The second player joins the invite UUID and is assigned Black.
- The server checks room membership, seat, turn, payload shape, square format, promotion choice and move legality.
- The server broadcasts a snapshot containing FEN, board, turn, PGN, move history, status and game result.
- Online draw offers require an opponent response; an accepted offer ends the game as a draw.
- Resignation records which colour resigned.
- Leaving or disconnecting ends the room. Reconnection/resume is not implemented.

For local and AI games, the draw control ends the game immediately as a draw; it is not a negotiated draw offer.

## Analysis flow

1. The frontend sends the current FEN and selected depth to `POST /api/analysis`.
2. `AnalysisService` validates the request, parses the FEN with chess.js, rejects terminal positions and normalizes the FEN.
3. The service calls the `ChessEngine` port.
4. `UciStockfishEngine` lazily starts the configured executable, performs UCI initialization, sets the requested MultiPV and searches either to a requested depth (manual analysis) or a bounded move-time budget (AI opponent).
5. The adapter returns best move, score, completed depth, nodes, engine time, principal variation and candidate lines.

Important details:

- Allowed depth is 1–22; default is 15. AI opponent requests additionally accept a bounded `moveTimeMs` from 100 to 5000 ms; the current frontend difficulty budgets range from 200 to 2500 ms.
- Candidate count defaults to three and is configurable from one through five.
- Scores are from the side-to-move perspective, not always White's perspective.
- One shared engine process supports one active search. `AnalysisService` serializes requests with a maximum of four pending/active requests; excess work is rejected with HTTP 503.
- The engine waits up to 30 seconds for `bestmove`; after timeout it sends `stop` and waits up to five seconds for recovery. Request cancellation is propagated to the UCI search.
- The evaluation bar reflects the last manual analysis response. It is not live analysis and can be stale/empty after the board changes.

## HTTP and realtime contracts

### HTTP

- `GET /api/health`: API liveness/configuration response. It does not verify that Stockfish can start.
- `POST /api/analysis`: FEN/depth analysis.
- `/api/accounts` and `/api/accounts/*`: deliberately return HTTP 503 while player accounts are paused.

### Socket.IO client-to-server events

| Event | Payload / intent |
|---|---|
| `game:create` | `{ username }` creates a room; creator is White. |
| `game:join` | `{ gameId, username }` joins as Black. |
| `game:move` | `{ gameId, from, to, promotion? }` requests a legal move. |
| `game:draw-offer` | Offers a draw to the opponent. |
| `game:draw-response` | `{ accept }` accepts or declines the pending offer. |
| `game:resign` | Resigns the caller's game. |
| `game:leave` | Leaves the current room. |

### Socket.IO server-to-client events

| Event | Meaning |
|---|---|
| `game:created` | Creator receives the initial room snapshot. |
| `game:joined` | Joining player receives the room snapshot. |
| `game:state` | Players receive an updated authoritative snapshot. |
| `game:error` | Command rejected; includes a code and message. |
| `game:ended` | Room ended because a player left or disconnected. |

The exact TypeScript payload definitions are in `packages/shared/src/index.ts`.

## Configuration and runtime dependencies

- Node.js 22.x and pnpm 10.x.
- `WEB_ORIGIN`: comma-separated CORS allow-list for HTTP and Socket.IO.
- `PORT` and `HOST`: API listener configuration.
- `STOCKFISH_PATH`: executable path; defaults to `stockfish` on PATH.
- Production Docker image installs Stockfish and sets its path to `/usr/games/stockfish`.
- Frontend `VITE_API_URL` is compiled at build time.
- No PostgreSQL connection is active in the current MVP. Account routes are disabled and no `DATABASE_URL` is required.
- Root pnpm overrides pin transitive `ws` to 8.23.1 to avoid the high-severity WebSocket memory-exhaustion advisory found during Phase 7. CI runs `pnpm audit --prod --audit-level high`.

## Existing safeguards and fixes

1. Socket room joins are awaited; failed joins roll back the reserved seat.
2. Black's seat is reserved synchronously before awaiting Socket.IO room membership, preventing simultaneous joiners from claiming the same seat.
3. Socket payloads receive runtime validation because TypeScript types are erased at runtime.
4. chess.js remains the source of truth for legal moves.
5. Missing Stockfish is surfaced as a controlled analysis-unavailable response rather than a fabricated score.
6. Finished online games reject additional moves and draw actions.

## Known limitations and bottlenecks

These are implementation observations, not measured production performance results.

| Priority | Area | Current limitation | Suggested next step |
|---|---|---|---|
| High | Stockfish concurrency | One process and one search slot; requests are serialized through a bounded queue of four. | Add per-client/IP rate limits and observable queue metrics; consider a worker pool only after CPU measurements. |
| High | Search lifecycle | 30-second wait may be too short for depth 22; timeout recovery is bounded but a desynchronized engine is not explicitly restarted. | Separate startup/search timeouts, log depth/nodes/NPS/duration, restart on protocol desynchronization. |
| High | Request cancellation | Browser cancellation propagates to the running UCI search through AbortSignal. Manual analysis can also return after the position changes. | Propagate cancellation to `stop`; guard responses with request ID and FEN. |
| High | Public analysis endpoint | No authentication, per-IP rate limiting or result cache; a small in-process queue is bounded. | Add per-IP/client limits, bounded queue, HTTP 429 and cache keyed by FEN/depth/options. |
| Medium | Multiplayer lifecycle | Rooms live in a process-local Map; disconnect ends a game; restarts clear all rooms. | Add reconnect grace/resume and persistence only when product requirements justify it. |
| Medium | Socket connection | The multiplayer hook opens a Socket.IO connection on app mount, including AI/local sessions. | Connect lazily when Online mode is entered. |
| Medium | Health/readiness | Health endpoint reports API liveness and config only; it does not perform an engine readiness check. | Separate liveness from readiness and expose safe engine diagnostics. |
| Medium | UI maintainability | `App.tsx` contains the board, game controls, modes and analysis UI in one large component. | Extract board, analysis panel, move list and game controls into components/hooks without changing behavior. |
| Low | Snapshot traffic | Full FEN/PGN/history/board snapshots are sent on every move. | Profile payload sizes first; consider compact move events plus periodic snapshots. |
| Low | Evaluation bar | It shows the last manual analysis, not a live evaluation. | Add explicit auto-analysis policy only after client/server compute strategy is decided. |

Do not assume the server CPU is the sole analysis bottleneck without collecting Render CPU, memory, Stockfish NPS, search duration, achieved depth and concurrency measurements.

## Production security and operational boundaries

- Fastify CORS and Socket.IO CORS use the configured `WEB_ORIGIN` allow-list; the production Blueprint supplies the public web origin.
- The API binds to `0.0.0.0` for container hosting. Keep the API origin restricted to intended browser origins; CORS is not authentication and does not prevent non-browser clients from calling public endpoints.
- Analysis input is validated (FEN length and legality, depth 1–22, Elo 1320–3190, MultiPV 1–5). The analysis queue is bounded at four pending/active requests, but there is no per-IP rate limit, authentication or distributed admission control.
- Socket.IO handlers validate room membership, turn ownership, usernames, UUID-like room IDs, board squares, promotion choices and draw responses. There is no per-socket event rate limiter or room lifetime/idle cleanup policy; rooms are process-local and removed when a player leaves/disconnects.
- Account routes remain disabled at the application entry point. Retained account service/repository/migration code is not activated and must not be described as available.
- Docker runtime uses a non-root `appuser`, installs only the Stockfish runtime package in the final stage, and sets `NODE_ENV=production`.
- Render auto-deploy is off. A passing CI workflow is not evidence of a production deployment or a live smoke test.

## Production security and operational boundaries

- Fastify and Socket.IO CORS use the configured `WEB_ORIGIN` allow-list. CORS is not authentication and does not block direct non-browser clients.
- Analysis input is validated (FEN length and legality, depth 1–22, Elo 1320–3190, MultiPV 1–5). The in-process queue is bounded at four pending/active requests, but there is no per-IP rate limit, authentication or distributed admission control.
- Socket.IO validates room membership, turn ownership, usernames, room IDs, squares, promotion choices and draw responses. No per-socket event rate limiter or idle-room TTL is implemented; rooms are process-local and removed when a player leaves/disconnects.
- Account routes remain disabled at the application entry point. Retained account code and SQL migration are not active runtime functionality.
- The Docker runtime uses a non-root `appuser`, installs Stockfish in the final stage and sets `NODE_ENV=production`.
- Render automatic deployment is off. Passing CI is not evidence of a live deployment or smoke test.

## Tests and verification

The server uses Node's test runner through `tsx --test`. Existing tests cover chess domain behavior, room service commands, analysis validation and UCI info parsing.

Useful commands:

```bash
pnpm typecheck
pnpm build
pnpm test
```

A passing unit suite does not replace:
- A real Stockfish executable lifecycle test.
- Two-browser Socket.IO integration tests.
- Browser/UI regression tests.
- Concurrent analysis and timeout/recovery tests.
- Render smoke tests after an explicitly approved deployment.

## Future architecture decisions

- Keep the server authoritative for online chess moves.
- Consider Stockfish WASM in a Web Worker for local client-side analysis to move compute off the API; benchmark device performance and battery/thermal impact before switching.
- Keep manual analysis depth and AI opponent time budgets independent. Current AI time budgets improve responsiveness but are not calibrated Elo guarantees; use automated match testing before making rating-accuracy claims.
- Add accounts only as a separate milestone with dedicated PostgreSQL, migrations, authentication hardening and tests.
- Do not introduce Redis, PostgreSQL or multiple API instances until persistence/reconnect/scaling requirements are approved.
