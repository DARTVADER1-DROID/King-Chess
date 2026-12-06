# Architecture

## Dependency rule
`util <- domain <- application <- infrastructure, transport <- bootstrap`. Application code talks to the
outside world only through ports (`application/ports.hpp`, `engine_port.hpp`, `account_ports.hpp`):
`IEventPublisher`, `ITimerService`, `IIoLoop`, `IEngineGateway`, `IEngineAccessPolicy`, `IClock`,
`IRandom`, `IPlayerRepository`, `ISessionStore`, `IPasswordHasher`, `IWorkQueue`. Every port has a
fake in `server/tests/fakes.hpp`, so the whole application layer is tested without sockets or processes.
The CMake link graph mirrors the rule and `tools/check_layers.py` checks the includes (and forbids OS
headers in domain and application).

## Threading model
One event-loop thread (`EpollLoop`) owns all game state, sockets, timers and engine pipes, so game logic
needs no locks. The only other threads are the password-hashing `ThreadPool` (results come back through
`IIoLoop::post`). Stockfish runs as separate processes, so engine compute never blocks the loop.
Consequence: one process scales to the number of connections the loop can service (see the load test in
`IMPLEMENTATION_STATUS.md`), not to multiple cores; scaling out needs the persistence work listed there.

## Domain
`Position` (8x8 mailbox, legal move generation, FEN, SAN, Zobrist hash) is verified against published perft
counts. `Game` stores moves as UCI+SAN, caches the status once per move, tracks repetitions, and supports
rewind (takeback). Automatic draws: fivefold repetition, 75-move rule, stalemate, insufficient material.
Threefold and 50-move are claimable. Promotion must be explicit. `GameClock` is a pure object driven by
injected time.

## Rooms (`RoomService`)
States: `Waiting -> Active -> Finished` (or `Aborted`, which removes the room). A seat is identified by a
server-generated `playerId` plus a secret `seatToken` (only its SHA-256 is stored). Disconnecting starts a
grace timer; `game.resume` restores the seat from a snapshot. Leaving a finished game only detaches: the
opponent keeps the board and result until the finished-room TTL. Draw offers: one pending, cooldown after a
decline, bounded per game. Clocks are server-side with one timer per game. Rematch swaps colours and issues
new tokens. Engine rooms are rooms whose second seat is Stockfish: the server schedules the engine move,
retries `ENGINE_BUSY` with backoff, reports `engine.error`, and cancels the search on leave, disconnect or
takeback.

## Engine subsystem
`EnginePool` owns N `UciSession`s (one process each) behind a bounded two-class queue (moves before
analysis), per-owner limits, wait timeouts, an LRU result cache and coalescing of identical analysis
requests. `UciSession` is an explicit state machine (`Starting, Idle, Preparing, Searching, Stopping,
Dead`):

* every search starts with `isready`, and everything printed before its `readyok` is discarded, so a stale
  `bestmove` can never answer another search;
* one `bestmove` is consumed per `go`; if `stop` is not answered within the grace period the process is
  killed and respawned (exponential backoff);
* at the soft deadline `stop` is sent and the best-so-far result is returned with `truncated=true`;
* options are sent only when they changed; MultiPV 1 for moves;
* capabilities (Elo range, MultiPV) are probed from the engine's `option` lines and enforced.

## Transport
A small HTTP/1.1 parser and RFC 6455 framing implementation on non-blocking sockets: WebSocket origin
allowlist, frame and message size caps, fragmentation, UTF-8 validation, ping/pong heartbeat, outbound queue
cap with slow-consumer disconnect, per-IP connection cap, slowloris timeout, graceful drain on SIGTERM.
`X-Forwarded-For` is honoured only with `KC_TRUST_PROXY_HOPS`.
