# Operations

## Configuration (selected `KC_*` variables)
| Variable | Default | Meaning |
|---|---|---|
| `KC_HOST`, `KC_PORT` | `0.0.0.0`, `3001` | listen address |
| `KC_ALLOWED_ORIGINS` | `http://localhost:5173` | comma list; WebSocket and CORS allowlist |
| `KC_ALLOW_NO_ORIGIN` | `true` | accept WebSocket clients that send no `Origin` (non-browser) |
| `KC_TRUST_PROXY_HOPS` | `0` | number of trusted reverse proxies (client IP from `X-Forwarded-For`) |
| `KC_ENGINE_PATH` | `stockfish` | engine binary |
| `KC_ENGINE_POOL_SIZE` | `2` | engine processes |
| `KC_ENGINE_QUEUE_MAX` | `64` | queued searches before `ENGINE_BUSY` |
| `KC_ANALYSIS_MAX_MS` | `15000` | soft deadline for analysis searches |
| `KC_GRACE_MS` | `60000` | disconnect grace before abandonment |
| `KC_FINISHED_TTL_MS` / `KC_WAITING_TTL_MS` | `600000` / `900000` | how long finished / unjoined rooms live |
| `KC_MAX_ROOMS`, `KC_MAX_OPEN_ROOMS_PER_IP` | `5000`, `5` | room caps |
| `KC_MAX_CONNECTIONS`, `KC_MAX_CONNECTIONS_PER_IP` | `10000`, `50` | connection caps |
| `KC_MSG_RATE_PER_SEC`, `KC_MSG_BURST` | `20`, `40` | per-connection message budget |
| `KC_HTTP_ANALYSIS` | `false` | enable `POST /api/analysis` |
| `KC_ACCOUNTS_ENABLED` | `false` | enable the accounts routes (in-memory stores) |
| `KC_COOKIE_SECURE`, `KC_COOKIE_SAMESITE` | `true`, `Lax` | session cookie attributes (`None` requires `Secure`) |
| `KC_LOG_LEVEL` | `info` | `debug`, `info`, `warn`, `error`, `off` |

Every variable is range-checked in `server/src/util/config.cpp`; an invalid configuration exits with code 1
and lists all problems. Exit codes: 0 clean shutdown, 1 invalid configuration, 2 cannot listen.

## Health and shutdown
Liveness: `/api/health/live`. Readiness: `/api/health/ready` (needs a healthy engine). Containers use
`king-chess-server --healthcheck`. On SIGTERM or SIGINT the server stops accepting, sends
`server.shutting_down`, waits `KC_SHUTDOWN_DRAIN_MS`, closes connections with 1001, stops the engines and
exits 0. A second signal exits immediately.

## Metrics (`/metrics`)
`kc_connections`, `kc_ws_connections_total`, `kc_connections_rejected_total`, `kc_slow_consumers_dropped_total`,
`kc_ws_origin_rejected_total`, `kc_http_responses_total{status}`, `kc_messages_total`,
`kc_protocol_violations_total{kind}`, `kc_rate_limited_total{scope}`, `kc_rooms{state}`,
`kc_games_created_total`, `kc_games_finished_total{reason}`, `kc_games_aborted_total{reason}`, `kc_moves_total`,
`kc_rematches_total`, `kc_engine_healthy`, `kc_engine_queue_depth`, `kc_engine_idle_sessions`,
`kc_engine_searches_total`, `kc_engine_truncated_total`, `kc_engine_cancelled_total`,
`kc_engine_cache_hits_total`, `kc_engine_coalesced_total`, `kc_engine_rejected_total{reason}`,
`kc_engine_restarts_total`, `kc_engine_stop_timeouts_total`, `kc_engine_search_ms_sum/_count`.

## Deployment notes
* Game state is in memory: a restart ends all games (clients get `server.shutting_down` first). Run a single
  instance. Do not use a hosting tier that sleeps.
* Put TLS in front (reverse proxy or platform) and set `KC_TRUST_PROXY_HOPS`. If the web app and the API are on
  different registrable domains the session cookie needs `SameSite=None; Secure` (the accounts routes also check
  `Origin` and require `X-CSRF-Token` for logout and delete); same-site custom domains avoid this.
* Strength limiting depends on the engine build: the server reads the Elo range from the engine at startup.
  `EngineBudget` (per-rating move time) holds starting values that should be calibrated against your build.
* Accounts use in-memory stores and PBKDF2-HMAC-SHA256; for production persistence implement the repository
  ports on PostgreSQL (`server/migrations/001_player_accounts.sql`) and, if you prefer, an Argon2id
  `IPasswordHasher`. Passwords are hashed on a bounded worker pool, never on the event loop.
