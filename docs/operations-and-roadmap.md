# Operations and project handover

## Current repository state

- Repository: `DARTVADER1-DROID/King-Chess`.
- Default branch: `main`.
- Frontend revamp is being developed as a sequence of stacked pull requests. Always inspect the live PR heads and merge state before continuing; this document is not authoritative for current branch SHAs.
- Render auto-deploy is explicitly disabled in `render.yaml`. Do not enable it or deploy without explicit approval.
- CI now runs for every pull-request target branch, uses read-only repository permissions, cancels superseded runs and audits production dependencies. Dependency installation is not yet frozen because no pnpm lockfile is committed.
- Player accounts are intentionally disabled. The application entry point returns HTTP 503 for `/api/accounts` routes and does not connect to PostgreSQL.

## Implemented product surface

- React/Vite client-side rendered chess application.
- AI play with White/Black selection and Stockfish UCI Elo target presets.
- Local same-device play.
- Invite-code online multiplayer with server-authoritative moves and room snapshots.
- Optional manual Stockfish analysis, candidate lines, non-destructive variation preview and evaluation bar.
- Move history, board orientation, undo in supported modes, draw actions and resignation.
- Browser-local player preferences; no account or cloud profile.

See `README.md` for user-facing behavior and `docs/architecture-and-review.md` for code-level ownership and contracts.

## Operational boundaries and known risks

### Analysis engine

- One Stockfish process and one active engine search.
- `AnalysisService` serializes analysis requests and bounds pending/active work at four requests; excess requests are rejected.
- Search waits up to 30 seconds for `bestmove`, then attempts bounded stop/recovery.
- Request cancellation is propagated to the engine.
- There is no per-IP rate limiting, authentication, distributed queue or result cache. Public exposure therefore requires an explicit traffic/abuse mitigation decision before production scale-up.
- `GET /api/health` reports API liveness/configuration, not Stockfish readiness.

### Multiplayer

- Room state is held in process memory. A process restart clears rooms; player disconnect ends a room.
- Server validates room membership, seat/turn ownership, payload shape and chess legality.
- No reconnect/resume, persistence, multi-instance coordination, per-socket rate limiting or idle-room TTL is implemented.
- Keep the API at one instance while rooms are process-local.

### Accounts and data

- Accounts are paused. Account route registration, database connection and migration execution are not active.
- Do not provision PostgreSQL, add `DATABASE_URL`, expose account endpoints or reuse another project's database without a separate approved milestone.

### Hosting

- The Render Blueprint defines one Docker API service and one static web service.
- Automatic deployment is off.
- Verify actual Render service names, branch settings, origins and environment variables in the dashboard before any approved release. Repository hostnames are configuration references, not proof of live service status.

## Required checks before any release

1. Confirm the intended PR sequence is reviewed and merged in order; do not retarget stacked PRs prematurely.
2. Confirm CI is triggered by the pull request itself, not only by a push to its source branch.
3. Confirm dependency installation is reproducible from a committed lockfile using frozen-lockfile mode.
4. Run typecheck, production build, Node tests, Python browser/contract tests and the Stockfish benchmark.
5. Inspect responsive screenshots and keyboard/screen-reader semantics.
6. Review dependency advisories and update policy; document accepted exceptions rather than suppressing failures.
7. Verify production environment variables and allowed origins against the Render dashboard.
8. Deploy only after explicit approval, then run the smoke-test checklist in `DEPLOYMENT.md`.
9. Record the deployed commit SHA and actual smoke-test results. A successful build or health endpoint alone is not a release sign-off.

## Documentation ownership

- User-facing functionality and local commands: `README.md`.
- Render resources, environment variables and smoke tests: `DEPLOYMENT.md`.
- Module boundaries, contracts and technical limitations: `docs/architecture-and-review.md`.
- Operational pause state, known risks and release gates: this file.
