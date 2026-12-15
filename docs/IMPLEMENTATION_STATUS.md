# Implementation status

This document is the honest account of what exists, how it was checked, and what was **not** done or **not verified**.
Statuses: **Fixed** (implemented and covered by a test that fails without the fix), **Partial**, **Open** (not
implemented), **Unverified** (written, but could not be run in the environment that produced this repository).

## 1. Evidence

| Check | Result |
|---|---|
| C++ unit tests (domain 15, engine 18, rooms 33, protocol 14, util 9, transport 8, accounts 9) | 106 / 106 pass |
| End-to-end tests (real server binary, real sockets, fake engine; every server message validated against the schema) | 33 / 33 pass |
| Same unit and end-to-end suites under AddressSanitizer + UndefinedBehaviorSanitizer (leak detection on shutdown) | clean |
| Move generation | matches published perft counts for 6 standard positions (start position to depth 4, Kiwipete to 3, positions 3, 4, 5, 6) |
| Architecture rule (`server/tools/check_layers.py`) | passes; self-test proves it catches violations |
| Protocol drift (`tools/validate_protocol.py`): fixtures vs schema, error codes vs schema, generated TypeScript up to date | passes |
| Web: type-check of the whole client | clean, **against stand-in declarations for react and chess.js** (real packages could not be installed offline) |
| Web: unit tests of the pure client logic (navigation, reducer, labels, evaluation, protocol helpers, storage, copy) | 29 / 29 pass |
| Web redesign (`docs/DESIGN.md`): Tailwind compiled with the real v4 compiler; the app bundled and driven in headless Chromium against the real server; screens reviewed at phone, tablet and desktop sizes; every class used compiles to CSS | done. Not covered: real `chess.js` (a stand-in with the same API was used for the preview), `vite build`, Safari/Firefox |
| Clean build of the packaged tree from scratch (`make all`, one core, GCC 13) | about 100 s; the same test suites then pass. This run found one real bug (close frames could be lost to a TCP reset when closing a flooding client), fixed with a lingering close |
| Load test (`server/tests/load/ws_load.py`, single-core machine, Python client on the same core) | 10,000 concurrent connections / 5,000 games / 30,000 moves, 0 errors, server CPU 1.5 s, RSS 38 MB. Client-bound latency, so the numbers are a floor, not a limit |

Test counts and commands: see the README.

## 2. What was not verified (please do these first)

1. **CMake build.** `cmake` was not available. `server/Makefile` (which mirrors it) is what was exercised. Run
   `cmake --preset release && cmake --build --preset release && ctest --preset release` once.
2. **Docker image and CI workflow.** Written, never run. The Dockerfile builds Stockfish from tag `sf_17.1` (verify the tag,
   then pin to a commit; no checksum is recorded because none could be verified offline) and uses GCC 12 (Debian bookworm).
3. **A real Stockfish.** All engine behaviour was tested with a scriptable fake UCI engine (crashes, ignored `stop`, stale or
   duplicate `bestmove`, garbage output, slow start, missing Elo options) and unit tests of the parser on realistic lines.
   Run the end-to-end suite once with `KC_FAKE_ENGINE_BIN` unset and a real engine for a smoke test, and calibrate `EngineBudget`.
4. **The web client with the real toolchain.** The redesigned client was exercised in headless Chromium through an esbuild bundle
   (with a stand-in for `chess.js`) against the real server, but `npm install`, `vite build`, the real `chess.js` and other browsers
   were not run. The original Playwright UI tests were not ported.
5. **Platforms.** Linux only (epoll, `signalfd`, `getrandom`). macOS or Windows need a different `IIoLoop` implementation.
6. `apps/web/package-lock.json` could not be generated offline. CI uses `npm ci`, which fails until you run `npm install` once and
   commit the lockfile.

## 3. Deliberate deviations from the plan document

| Plan | What was built | Why |
|---|---|---|
| Drogon or Boost.Beast | own HTTP/1.1 + RFC 6455 on epoll | zero third-party dependencies (nothing could be downloaded; also removes supply-chain surface). Cost: more code to own and review |
| `chess-library` behind `IPositionRules` | own move generator, perft-verified | same reason. The rules sit behind the `Position` class, no interface was extracted |
| Sharded event loops, engine on its own reactor | one event-loop thread (+ hashing thread pool) | simpler and lock-free; scales to many connections but not across cores |
| vcpkg manifest | no dependencies | nothing to pin on the server |
| `engine.move` message | folded into `game.move_applied` with `"by":"engine"` | one code path for moves |
| Argon2id, PostgreSQL | PBKDF2-HMAC-SHA256 (600,000 iterations), in-memory stores | no libraries available. Ports are in place; SQL migration provided |
| Threefold/50-move claim by the player to move | claim allowed for either player | simpler, matches common server behaviour |
| Timeout always loses | timeout always loses (FIDE gives a draw when the opponent cannot possibly mate) | not implemented |
| Takeback | engine rooms, untimed only | by design |

## 4. Defect register status

### Engine
| ID | Status | Where / proof |
|---|---|---|
| ENG-01 crash on dead engine | Fixed | `UciSession` owns all streams; `SIGPIPE` ignored, EPIPE handled. Tests: `engine_crash_mid_search_fails_job_and_recovers`, `missing_binary_is_unavailable_not_crash`, e2e `crash_on_go` |
| ENG-02 stale `bestmove` | Fixed | `isready` barrier, kill on ignored `stop`. Tests: `stale_bestmove_never_answers_next_search`, `ignored_stop_kills_and_respawns` |
| ENG-03 single engine, 503 | Fixed | pool + bounded queue + `ENGINE_BUSY` with `retryAfterMs`. Tests: queue, priority, parallel sessions |
| ENG-04 timeout discards result | Fixed | soft deadline returns best-so-far (`truncated`). Test: `soft_deadline_salvages_best_so_far` |
| ENG-05 no cancellation | Fixed | `cancel` everywhere (leave, disconnect, takeback, `analysis.cancel`, HTTP client abort). Tests incl. e2e `leaving_engine_game_cancels_search`, `http_analysis...client_abort_cancels` |
| ENG-06 depth-only limits | Fixed | per-purpose budgets, no depth-22 default. Move times are starting values to calibrate |
| ENG-07 Elo range assumption | Fixed (probe) / Partial (pin) | range probed from the engine; Dockerfile pins a tag, not a checksum |
| ENG-08 bound scores treated as exact | Fixed | parser test + `UciSession::noteInfo` |
| ENG-09 regex parsing | Fixed | single-pass tokenizer |
| ENG-10 redundant options | Fixed | test `options_sent_only_when_changed`; MultiPV 1 for moves |
| ENG-11 health | Fixed | `/live` and `/ready`; e2e `ready_is_503_when_engine_missing` |

### Security
| ID | Status | Notes |
|---|---|---|
| SEC-01 open analysis endpoint | Fixed | WS analysis is session-bound and rate limited; HTTP analysis is off by default and IP limited |
| SEC-02 DB TLS verification | **Open** | no PostgreSQL adapter exists; requirement is `sslmode=verify-full` when one is written |
| SEC-03 login timing | Fixed | one verification always; test counts verifications |
| SEC-04 hashing on request path / no limits | Fixed | worker pool, bounded queue, per-IP and per-identifier limits; e2e proves the loop stays responsive |
| SEC-05 cookies / CSRF | Fixed (code) | configurable `SameSite`/`Secure`, Origin check, per-session CSRF token. Whether to use same-site domains is a deployment decision |
| SEC-06 expired sessions | Fixed | purge job, expiry checks |
| SEC-07 misnamed / dead code | Fixed | not ported |
| SEC-08 socket abuse | Fixed | origin allowlist, size caps, token bucket + strikes, slow-consumer drop, per-IP cap |
| SEC-09 socket id as identity | Fixed | `playerId` + secret `seatToken` |
| SEC-10 engine help in live games | Fixed (WS path) | `engineAccessAllowed`; residual risk: a second device. Test coverage in unit and e2e |

### Game logic
| ID | Status | Notes |
|---|---|---|
| GAME-01 identity / disconnect | Fixed | grace period + `game.resume`; e2e `disconnect_then_resume_keeps_the_game` |
| GAME-02 resign/join states | Fixed | tests in `test_room` |
| GAME-03 leave wipes finished game | Fixed | e2e `leave_after_checkmate_keeps_opponents_result` |
| GAME-04 draw spam | Fixed | cooldown, limit, one pending |
| GAME-05 forced queen | Fixed | explicit promotion; picker in the client |
| GAME-06 no clocks | Fixed | server clocks and flag timers; FIDE insufficient-material timeout nuance not implemented |
| GAME-07 auto threefold | Fixed | claim message; automatic only at fivefold / 75-move |
| GAME-08 quadratic snapshots | Fixed | deltas; e2e `move_message_size_constant` |
| GAME-09 repeated status computation | Fixed | cached per move |
| GAME-10 rematch | Fixed | |
| GAME-11 TTLs and caps | Fixed | |
| GAME-12 in-memory only | **Open** | no `IGameStore` port and no persistence were built; single instance, restart ends games |

### Architecture, operations, documentation
| ID | Status | Notes |
|---|---|---|
| ARCH-01 layering | Fixed | link graph + `check_layers.py` test |
| ARCH-02 god class | Partial | `RoomService` is still large (rules for seats, timers and engine rooms live together); `Room`, `DrawNegotiation`, `GameClock`, protocol parsing/building, analysis and routing are separate. `SeatRegistry` and `ClockService` were not extracted |
| ARCH-03 dead code | Fixed | not ported |
| ARCH-04 duplicated contracts | Fixed / Partial | one schema, generated TS, drift checks, live output validated; the C++ request validators are hand written and checked by shared fixtures |
| ARCH-05 domain tied to chess.js | Fixed | |
| ARCH-06 scattered config | Fixed | one validated `Config` |
| OPS-01 lockfile | Fixed (server) / Open (web) | server has no dependencies; web lockfile must be generated |
| OPS-02 SIGTERM | Fixed | e2e `sigterm_notifies_clients_drains_and_exits_cleanly` |
| OPS-03 Docker | Unverified | multi-stage, non-root, `tini`, `HEALTHCHECK` |
| OPS-04 CI / deploy from main | Unverified | `.github/workflows/ci.yml`, `render.yaml` (no lint/format job: no `.clang-format` was authored) |
| OPS-05 test gaps | Fixed | see section 1 |
| DOC-01 docs contradict code | Fixed | docs rewritten for the new code |

### Web client
| ID | Status | Proof |
|---|---|---|
| CLI-01 undo | Fixed | local undo replays PGN (history kept); engine takeback is server-side (`test_room` takeback tests, both colours) |
| CLI-02 labels | Fixed | `labels.test.ts` |
| CLI-03 Back/Forward desync | Fixed | `navigation.ts` is the single transition rule (`navigation.test.ts`) |
| CLI-04 new game / AI loop | Fixed | engine games are server rooms; no client effect loop |
| CLI-05 inert eval bar | Fixed | bar only appears with a result for the current position |
| CLI-06 one-shot connection | Fixed | unlimited backoff reconnect; resume after reload |
| CLI-07 selection reset | Fixed | resets only when the position changes |
| CLI-08 score perspective | Fixed | all scores from White's view (`evaluation.test.ts`) |
| CLI-09 initial hash | Fixed | default mode is `ai` |
| CLI-10 silent wipe | Fixed | confirmation, local game persisted |
| CLI-11 minor items | Fixed | stale analysis guard, safe storage, copy label resets, auto-flip |

Everything in the client table is type-checked and the pure parts are unit tested; the interactive behaviour needs a browser pass.

## 5. Suggested next steps
1. Run the six items in section 2.
2. Persistence (`IGameStore` + PostgreSQL adapters, `sslmode=verify-full`) so restarts can resume games and a second instance is possible.
3. Calibrate `EngineBudget` with real games; add a real-engine CI job.
4. Extract `SeatRegistry` / `ClockService` from `RoomService`; add `.clang-format`, clang-tidy and a format job.
5. Port the Playwright UI tests to the new client.
