# King Chess

A chess platform: a **C++20 realtime server** (HTTP + WebSocket, server-authoritative games, Stockfish
integration) and a **React web client**. This repository is the C++ migration and refactor of the
original TypeScript server, together with the client changes that the new protocol requires.

```
server/        C++ server (layered: util < domain < application < infrastructure / transport < bootstrap)
protocol/      JSON Schema (single source of truth for the wire protocol) + shared test fixtures
apps/web/      React client (typed from the schema, server-authoritative)
tools/         protocol checks and TypeScript type generator
docs/          architecture, protocol, operations, implementation status
docker/        container image (server + pinned Stockfish)
```

**Read `docs/IMPLEMENTATION_STATUS.md` first**: it states exactly what was built, what was verified and how,
what was not verified, and which parts of the original plan were deliberately changed or left open.

## Quick start

Requirements: a C++20 compiler (GCC 12+ / Clang 15+), Linux (epoll), Python 3, and Stockfish on `PATH`
(or `KC_ENGINE_PATH`). The server has **no third-party C++ dependencies**.

```bash
cd server
make -j"$(nproc)" all            # dev build with plain make (CMake below is the canonical build)
KC_ENGINE_PATH=$(which stockfish) KC_ALLOWED_ORIGINS=http://localhost:5173 ./build/king-chess-server

cd ../apps/web && npm install && npm run dev      # http://localhost:5173 (proxies /api and /ws to :3001)
```

CMake: `cmake --preset release && cmake --build --preset release && ctest --preset release`
(presets: `dev`, `release`, `asan`).

## Tests

```bash
cd server && make test            # layer check + 106 unit tests (domain, engine, rooms, protocol, util, transport, accounts)
python3 tests/e2e/test_e2e.py     # 33 end-to-end tests against the real binary (needs `make all` first)
python3 tests/load/ws_load.py 1000 12   # indicative load test
make sanitize                     # unit tests under AddressSanitizer + UBSan
python3 tools/validate_protocol.py      # schema / fixtures / error-code / generated-types drift
cd apps/web && npm test           # 27 unit tests for the pure client logic
```

## Configuration

Everything is configured with `KC_*` environment variables, validated at startup (all problems are
reported together, exit code 1). See `docs/OPERATIONS.md`.

## Layout of the server

| Layer | Contents | May depend on |
|---|---|---|
| `util` | JSON, crypto, config, logging, metrics, rate limiting, LRU | nothing |
| `domain` | position and move generation, SAN, game rules, clocks | util |
| `application` | rooms, draws, rematch, engine rooms, analysis, accounts, protocol parsing and routing, **ports** | domain, util |
| `infrastructure` | epoll loop, UCI sessions, engine pool, thread pool, in-memory stores, PBKDF2 | application, domain, util |
| `transport` | HTTP/1.1 and WebSocket server, routes | application, domain, util (never infrastructure) |
| `bootstrap` | composition root, signals, health-check mode | everything |

`server/tools/check_layers.py` enforces this on every `#include` and runs as a test.
