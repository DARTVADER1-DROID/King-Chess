# Realtime protocol v1

Source of truth: `protocol/messages.schema.json`. TypeScript types are generated
(`python3 tools/gen_ts_types.py`); `tools/validate_protocol.py` fails CI when the fixtures, the error-code
list or the generated types drift, and the end-to-end tests validate **every message the server sends**
against the schema.

Transport: WebSocket at `/ws`, text frames only, JSON envelope `{ "v": 1, "type": "...", "id"?: "...", "payload": {...} }`.
Responses to a request echo its `id`. Maximum frame 4096 bytes (configurable).

## Client to server
`session.hello`, `ping`, `game.create`, `game.join`, `game.resume`, `game.move`, `game.resign`,
`game.draw.offer`, `game.draw.respond`, `game.draw.claim`, `game.rematch.offer`, `game.rematch.respond`,
`game.takeback` (engine games), `game.leave`, `game.engine.retry`, `analysis.request`, `analysis.cancel`.

`game.move` carries `expectedPly`; a stale value is answered with `STALE_PLY` plus a fresh snapshot, which makes
retries idempotent. A promoting move without `promotion` is `PROMOTION_REQUIRED`.

## Server to client
`session.ready` (sent on connect), `error`, `ack`, `pong`, `game.created`, `game.joined`, `game.snapshot`,
`game.move_applied` (a **delta**: ply, uci, san, fen, turn, status, clocks), `game.finished`,
`game.opponent_status`, `game.draw_state`, `game.rematch_state`, `game.rematch_started`, `game.aborted`,
`game.left`, `game.taken_over`, `engine.thinking`, `engine.error`, `analysis.result`, `analysis.cancelled`,
`server.shutting_down`.

`game.created`/`joined`/`rematch_started` include a secret `seatToken`; the client stores it (sessionStorage)
and presents it in `game.resume` after a disconnect or reload. Snapshots never contain tokens.

## Error codes
See `ErrorCode` in the schema. Errors may include `retryAfterMs`.

## WebSocket close codes
1000 normal, 1001 server shutting down or ping timeout, 1002 protocol error (unmasked frame, bad opcode...),
1003 binary frames, 1007 invalid UTF-8, 1008 rate limit abuse or slow consumer, 1009 message too large.

## HTTP
`GET /api/health/live`, `GET /api/health/ready` (503 until an engine is healthy), `GET /metrics`
(Prometheus text). Optional: `POST /api/analysis` (`KC_HTTP_ANALYSIS=true`, IP rate limited, cancelled when
the client disconnects), and `/api/accounts/*` (`KC_ACCOUNTS_ENABLED=true`).
