# Release readiness assessment

## Scope

This checklist assesses the current King Chess implementation and its release controls. It does not certify a live deployment, production traffic capacity, or a security audit by an external specialist.

## Verified in repository / CI

- TypeScript strict mode is enabled.
- CI runs typecheck, production build, Node tests, Python contract/browser tests and a Stockfish benchmark.
- Docker uses a multi-stage build and runs the API as non-root `appuser`.
- API and Socket.IO CORS use an explicit `WEB_ORIGIN` allow-list.
- Analysis validates FEN, depth, Elo and MultiPV; serializes work and bounds the in-process queue at four.
- Analysis cancellation is forwarded to the Stockfish adapter.
- Online moves are validated by the server; room/player/turn ownership is checked.
- Account endpoints remain disabled; no database is required by the active runtime.
- Render automatic deployment is disabled.

## Release blockers / owner decisions

| Area | Current state | Required before public production use |
|---|---|---|
| Dependency reproducibility | Lockfile bootstrap pending; CI currently installs without frozen lockfile | Commit reviewed `pnpm-lock.yaml`, then require frozen installs in every workflow |
| CI pull-request coverage | Prior workflow filtered PR target branches and missed stacked phase targets | Run workflow for every PR target; verify run is attached to the PR |
| Analysis abuse controls | Bounded process-local queue, no per-IP rate limit/auth/cache | Choose and implement ingress/per-IP limits and operational thresholds |
| Multiplayer abuse controls | Payload/ownership validation; no event rate limit or idle-room TTL | Define rate limits and room cleanup policy before public scale |
| Readiness | Health endpoint is liveness/configuration only | Add a separate readiness probe only if deployment orchestration requires it; do not make liveness depend on Stockfish |
| Resilience | One Stockfish process and one API instance; rooms are memory-only | Accept single-instance limitations or approve persistence/shared coordination as a separate scope |
| Live deployment | Auto-deploy disabled; no production smoke test performed by this phase | Explicit deploy approval, dashboard verification and recorded smoke-test results |
| Accounts | Disabled intentionally | Keep disabled until a separately approved auth/database security milestone |

## Release checklist

- [ ] All stacked PRs reviewed and merged in the documented order.
- [ ] CI checks run on the pull request and pass on the exact merge candidate SHA.
- [ ] A committed lockfile is used with frozen dependency installation.
- [ ] Dependency audit is reviewed; no untriaged critical/high advisories.
- [ ] Typecheck, build, unit, integration, browser and engine benchmark checks pass.
- [ ] Responsive screenshots and accessibility interactions are reviewed.
- [ ] Render service configuration, environment variables and CORS origins are verified in the dashboard.
- [ ] Owner explicitly approves deployment.
- [ ] Post-deploy smoke tests pass in two independent browsers for multiplayer.
- [ ] Deployed commit SHA, timestamp and smoke-test evidence are recorded.

## Non-goals of this phase

This phase does not enable accounts, add a database, introduce authentication, implement matchmaking/reconnect, scale Stockfish horizontally, provision new Render resources, change public API/Socket.IO contracts, or deploy services.
