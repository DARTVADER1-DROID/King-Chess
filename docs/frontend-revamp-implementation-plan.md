# King Chess — Frontend Revamp Implementation Plan

> Status: planning specification only  
> Audited baseline: **main** at **2cd5138239ff42947a0bb6afabb2c25d0a652cc5**  
> Target: production-quality redesign of the existing React/Vite client  
> Contract policy: preserve current HTTP and Socket.IO contracts  
> Deployment policy: no deployment is authorized by this plan

---

## 1. Executive decision

King Chess should receive a **structured frontend redesign and controlled component extraction**, not a framework rewrite. Retain React 19, Vite 6, TypeScript, chess.js, the pnpm workspace and the current hash-based route contract. Keep the app client-side rendered.

The product already has six useful workspaces and its core chess capabilities. The redesign should improve visual hierarchy, clarity, responsiveness, interaction feedback, accessibility and maintainability while preserving game semantics. It must not turn a visual project into a backend feature project.

The recommended direction is a quiet, premium chess workspace: warm ivory and restrained neutral surfaces, deep charcoal text, muted sage as the primary accent, a balanced board palette, crisp typography, consistent spacing and purposeful elevation. The board remains the visual anchor. The interface should feel deliberate rather than dashboard-heavy.

Implementation must proceed in small, reviewable phases. Each phase preserves existing behavior, adds regression coverage and is independently verifiable. Do not combine a full visual redesign, state-management rewrite, new router, new UI framework and protocol changes in one change set.

### Decisions

| Topic | Decision |
|---|---|
| Rendering | Keep CSR with React 19 + Vite |
| Routing | Keep the six current hash routes and deep-link behavior |
| Chess rules | Keep chess.js as the client rules/position helper |
| Online authority | Server remains authoritative; UI waits for server snapshots |
| Analysis | Keep current HTTP endpoint, cancellation and stale-response guards |
| Styling | Establish design tokens and feature-organized styles; no CSS framework migration |
| Dependencies | Add none by default; justify any dependency against native React/CSS |
| Accounts | Remain disabled; do not expose account UI or login/profile flows |
| Persistence | Keep current browser-local preferences; do not imply saved game history |
| Deployment | No production deploy from this planning PR |

---

## 2. Baseline audit and evidence

This plan was written against the current main commit shown above. The following source was inspected directly:

- apps/web/src/App.tsx
- apps/web/src/style.css
- apps/web/src/main.tsx
- apps/web/src/hooks/useMultiplayerGame.ts
- apps/web/src/lib/api.ts
- apps/web/src/lib/aiRatings.ts
- apps/web/src/lib/undoGame.ts
- apps/web/src/components/PlayerSettings.tsx
- apps/web/src/components/EvaluationBar.tsx
- apps/web/src/components/PromotionDialog.tsx
- apps/web/package.json, root package.json and pnpm-workspace.yaml
- packages/shared/src/index.ts
- apps/server/src/analysis/AnalysisService.ts
- apps/server/src/transport/http/registerAnalysisRoutes.ts
- apps/server/src/transport/socket/registerGameHandlers.ts
- apps/server/src/application/games/GameRoomService.ts
- docs/architecture-and-review.md, docs/operations-and-roadmap.md, README.md and DEPLOYMENT.md
- .github/workflows/ci.yml
- tests/test_workspace_contract.py, tests/test_ui_functional.py
- apps/server/test/frontend-regressions.test.ts

This is a focused source audit of the frontend and the contracts it consumes, not a claim that every repository file or every production scenario has been exhaustively tested.

### 2.1 Existing product surface

The application currently exposes six hash-addressable workspaces:

| Hash | Workspace | Current responsibility |
|---|---|---|
| #ai | Play vs AI | Human-versus-Stockfish game, side selection, strength selection, optional analysis |
| #local | Local | Two players sharing one browser/device |
| #online | Online | Create/join invite room, realtime game and room controls |
| #analysis | Analysis | Dedicated position analysis and candidate variation exploration |
| #history | History | Current game's move list without the board |
| #settings | Settings | Player display name and persisted play/analysis preferences |

Unknown and empty hashes fall back to #ai. Browser back/forward and direct deep links are covered by existing tests. The redesign must preserve these URLs and route semantics.

### 2.2 Current implementation shape

- App.tsx currently owns navigation, game modes, board interaction, AI requests, analysis requests, variation preview, move history, settings wiring, online room UI and several transient states.
- style.css is a large global stylesheet containing layout, board, mode, analysis, history, settings, promotion, navigation and responsive rules. Some rules are grouped by feature but remain in one file.
- useMultiplayerGame creates the Socket.IO connection on mount, including when the user is only playing AI or local games.
- The board is built from 64 native buttons and Unicode chess glyphs. This is a sound interaction foundation, but glyph rendering can vary by platform and needs cross-device visual validation.
- Existing components already separate player settings, the evaluation bar and promotion selection. These are useful foundations; do not replace them merely to rename them.
- The current evaluation display represents the last completed manual analysis result. It is not a continuous live engine feed and can be stale after a position changes.
- The top-bar server indicator calls GET /api/health. That endpoint reports API liveness/configuration, not Stockfish readiness.
- Current browser coverage uses Playwright through Python. CI already runs typecheck, build, server tests and browser/UI tests.

### 2.3 Known UI and maintainability opportunities

These are redesign opportunities, not assertions that the current app is unusable:

1. The page header, navigation, controls and side cards compete for attention; the board should have clearer visual priority.
2. Several helper labels and supporting texts are extremely small. Increase readable body/control text without making the board workspace feel crowded.
3. Many controls have similar visual weight. Primary actions, secondary actions, destructive actions and contextual actions need distinct treatment.
4. The single large app component makes presentation changes risky because state transitions and game rules are interleaved with markup.
5. The stylesheet has accumulated feature-specific overrides. A tokenized and feature-organized structure will make future changes safer.
6. Mobile layout currently stacks the game columns, but the redesign needs deliberate ordering, control sizing, touch targets, overflow handling and narrow-device validation.
7. Online connection and room states need clear, distinct messaging: connecting, connected, creating/joining, waiting for opponent, active, opponent turn, draw offer, ended, disconnected and recoverable error.
8. Empty states, pending states, engine errors and copy-invite feedback should be designed as first-class UI states rather than incidental text.
9. A consistent board-piece rendering strategy needs validation on Android, Windows and common desktop browsers before choosing an asset approach.

---

## 3. Product and scope boundaries

### 3.1 Goals

- Deliver a coherent visual system across all six workspaces.
- Make the board, player identity, turn and game status immediately understandable.
- Make the most likely action obvious without hiding less common actions.
- Improve mobile ergonomics, responsive behavior and accessibility.
- Separate presentation components from game/session orchestration.
- Preserve all existing supported gameplay and analysis behavior.
- Keep UI feedback accurate to current backend capabilities.
- Build a testable structure that supports incremental future work.

### 3.2 Explicit non-goals

The following must not be added as part of this revamp:

- Player accounts, registration, login, password reset, profiles or cloud identity.
- Database provisioning, saved games, server-side history or ratings persistence.
- Matchmaking, public lobbies, spectators or invitations beyond the current invite-code flow.
- Multiplayer reconnection/resume or room persistence.
- Chess clocks, tournaments, puzzles, opening explorer or new chess variants.
- New Stockfish runtime, browser/WASM engine, engine pool or server queue redesign.
- New API endpoints, changed event names, changed payloads or altered server authority.
- New AI rating calibration claims. Current UI exposes Stockfish UCI Elo presets; it must not imply a tournament-certified rating.
- A router migration, global state framework or large component library without a separate architecture decision.
- A production deployment.

### 3.3 Product truthfulness

The UI must accurately explain current limitations:

- Online rooms are in-memory and end when a player disconnects or the server restarts.
- There is no reconnect/resume protocol.
- The evaluation bar shows the last manual analysis response, not a continuously updated score.
- API health does not prove that Stockfish is ready.
- Local/AI draw behavior currently ends the game immediately; online draw is an offer/accept/decline interaction.
- Undo is supported in local and AI modes, but not online.
- AI strength values are engine UCI Elo limits/presets, not a guarantee of real-world playing strength.
- Game history is the current in-memory/browser session's move list, not persistent account history.

Avoid UI labels such as “Live evaluation”, “Saved games”, “Reconnect”, “Online players” or “Engine ready” unless the underlying feature is implemented separately.

---

## 4. Information architecture and navigation

Keep the existing six route values. The visual navigation can group them into a Play group (AI, Local, Online) and utility destinations (Analysis, History, Settings), but all six must remain directly addressable.

### 4.1 Global shell

The global shell should contain:

1. **Brand/home link** — returns to #ai and has an accessible name.
2. **Primary navigation** — six destinations, active state, keyboard operation and mobile overflow strategy.
3. **Service status** — compact, non-dominant indicator with truthful label (“API connected” / “API unavailable”); do not imply engine readiness.
4. **Page title and short context** — unique title/description for the active workspace.
5. **Main content landmark** — one clear main landmark, predictable focus order and no duplicate page-level headings.
6. **Feedback layer** — inline errors and non-blocking confirmation for actions such as copied invite code.

Do not put a persistent sidebar on narrow screens. On desktop, prefer restrained top navigation unless usability testing demonstrates a sidebar is materially better.

### 4.2 Route and navigation behavior

- Preserve #ai, #local, #online, #analysis, #history and #settings.
- Preserve unknown-hash fallback to AI.
- Preserve browser back/forward behavior.
- Preserve current mode transition cleanup when leaving an active online game.
- Navigation from an active online game must have a clearly defined leave/confirm policy. Do not silently strand a room or silently leave a game without the existing intended behavior.
- Do not create a new routing dependency. Encapsulate current hash parsing and navigation behind a small route module/hook.
- When navigating between utility workspaces, retain the current game session in memory as current behavior does; do not imply it is persisted after refresh.

---

## 5. Visual design system

The design should be quiet, readable and consistent. Use design tokens before applying one-off styles. Exact token values should be tuned from rendered screenshots, not treated as arbitrary truths.

### 5.1 Color roles

| Token role | Intended use |
|---|---|
| Canvas | Warm neutral page background |
| Surface / surface-raised | Main cards, dialogs and popovers |
| Text-primary | Main headings, player names, important values |
| Text-secondary | Supporting descriptions and metadata |
| Text-muted | Low-priority labels; never for essential instructions |
| Border-subtle / border-strong | Separation and control boundaries |
| Accent | Muted sage/forest green for primary actions and active states |
| Accent-soft | Selected navigation, subtle highlights and focus-adjacent surfaces |
| Success | Confirmed connected/completed state |
| Warning | Waiting, pending or degraded-but-recoverable state |
| Danger | Resign/leave confirmation and destructive/error states |
| Board-light / board-dark | Stable chessboard palette with sufficient piece contrast |
| Board-last-move / board-selected | Distinct last-move and selected-square states |
| Focus-ring | High-contrast keyboard focus indicator |

Rules:
- Use color with text/icon/state, never color alone.
- Avoid making every card green or every control a pill.
- Keep danger styling for genuinely destructive or irreversible actions.
- Verify contrast against WCAG 2.2 AA targets.
- Support forced-colors/high-contrast where practical.

### 5.2 Typography

- Use the existing system-font strategy unless visual validation demonstrates a need for a bundled font.
- Establish a small type scale for display heading, section heading, body, control, caption and metadata.
- Essential body and control text should generally be at least 14–16 CSS px on mobile; metadata should remain comfortably readable.
- Use tabular numerals for evaluation, move numbers and engine metrics.
- Use monospace only where it adds meaning (move notation, invite codes, numeric engine metrics).
- Avoid all-caps labels for long text; use them sparingly for short category labels.

### 5.3 Spacing, shape and elevation

- Define a consistent 4px-based spacing scale and use it throughout.
- Use a small radius scale: compact controls, standard cards and large modal surfaces.
- Prefer subtle borders and restrained shadows. The board frame may receive the strongest elevation because it is the primary focal object.
- Keep content widths controlled; do not stretch analysis text or settings forms across very wide screens.
- Use consistent control heights and align labels, fields and actions.

### 5.4 Chessboard visual system

- The board is the primary visual anchor and should be the largest stable element in the Play workspace.
- Preserve an exact 1:1 board ratio; never allow flex/grid sizing to distort squares.
- Use a consistent light/dark square palette and separate states for selected, legal target, capture target, last move, check and engine arrows.
- Coordinate labels must remain legible at small board sizes without obscuring pieces.
- Piece glyphs must be validated across Android/Chrome, Windows/Chrome and desktop Safari/Firefox where available. If glyph differences remain, evaluate a small locally bundled SVG piece set with a documented license and no runtime network dependency.
- Do not replace native square buttons with non-semantic divs.
- Keep arrows and highlights pointer-transparent except where a specific arrow is intentionally selectable; board moves must remain possible when analysis overlays are present.
- Do not rely on hover to expose legal targets or controls.

### 5.5 Motion

- Use short, purposeful transitions for hover, focus, selection and panel changes.
- Avoid animation that delays a move or blocks a user action.
- Respect prefers-reduced-motion.
- Do not animate the board position in a way that makes the current authoritative position ambiguous.
- Loading indicators must not be the only indication of a pending operation; include readable status text.

---

## 6. Screen-by-screen implementation specification

### 6.1 Play vs AI (#ai)

**Purpose:** start and play a game against Stockfish with minimal friction.

**Desktop layout**
- Center the workspace in a controlled max-width container.
- Board/player column takes the visual lead; contextual game panel sits beside it.
- Show the human and engine player strips immediately above/below the board with piece color and turn context.
- Keep board actions close to the board, not buried in the side panel.
- Place secondary analysis controls in a clearly separated panel.
- Avoid duplicating AI strength and side selection in multiple locations.

**Mobile layout**
- Board first, scaled to available width while preserving square geometry.
- Player identity and whose turn it is must remain visible without horizontal scrolling.
- Put primary game actions in a compact, touch-friendly action row below the board.
- Put move history and analysis details after the board/actions; do not force users to scroll past large settings cards before they can play.
- Allow advanced controls to collapse behind a clearly labeled disclosure, but do not hide primary move, undo or reset affordances.

**Required content and states**
- Player side selection (White/Black).
- Existing Stockfish strength presets and Maximum option.
- Current turn and status (thinking, your turn, check, checkmate, draw, game over, error).
- Board flip.
- Undo (only when supported and available).
- Reset/new game.
- Draw and resign actions with clear semantics.
- Optional analysis toggle, engine arrows and candidate preview.
- AI thinking state and recoverable error with retry.
- Disabled controls when the game is over or an operation makes interaction unsafe.

**Interaction requirements**
- When human chooses Black, Stockfish must still make the opening move.
- AI response requests continue to use multiPv: 1.
- Undo removes the human move and engine reply as currently defined, based on configured AI color.
- Do not let a delayed AI response apply to a new game/position; retain abort/stale-result protection.
- Promotion selection must remain explicit and stale-position-safe.
- A variation preview must not mutate the actual game position or PGN.
- Toggling analysis off clears overlays/preview as current behavior expects.

### 6.2 Local match (#local)

**Purpose:** two people play on one device.

- Reuse the exact same board and game-status components as AI mode.
- Remove engine-only controls and labels.
- Show both local player identities and whose turn it is.
- Make board orientation/flip behavior clear; do not infer that a local user is always White.
- Undo removes exactly one ply, not an entire pair of moves.
- Draw currently ends the local game immediately; label it honestly as “Agree draw” or an equivalent immediate action and use confirmation if the wording could be misunderstood.
- Resign must identify which side is resigning and who wins.
- Keep move history and reset behavior consistent with AI mode.
- No network connection should be required to play local games.

### 6.3 Online match (#online)

**Purpose:** create or join a private invite-code room and play against one other person.

**Lobby**
- Clear name field, create-room primary action, invite-code field and join action.
- Explain that the first player is White and the joining player is Black.
- Show realtime connection status and disable create/join when disconnected or required input is invalid.
- Normalize/trim input before submission; respect the server's 1–24 character username validation.
- Keep errors near the relevant form and expose them to assistive technology.

**Active room**
- Invite code in a readable, copyable field with visible success/failure feedback.
- Player seats and colors; waiting-for-opponent state.
- Current turn, server-authoritative game status and pending draw offer.
- Leave action distinct from resign. Leaving ends the room for both players under current server behavior; explain this before confirmation.
- Resign and draw controls only when the room has two players and the game is active.
- A received draw offer must expose Accept and Decline; do not silently auto-accept it.
- Display server error messages and disconnect/end reasons without implying reconnect/resume.

**Critical protocol rule**

Online moves are commands, not local commits. The UI may show a subtle pending affordance, but it must not update the canonical online board/PGN optimistically. The server's game:state snapshot is authoritative. If a command fails, retain the previous snapshot and show the server error.

**Connection lifecycle**
- Evaluate lazy Socket.IO connection as part of this phase because the current hook connects on app mount.
- If adopted, connect only while Online is active or a room is intentionally being managed; cleanly disconnect when leaving Online according to current leave-game semantics.
- Preserve existing reconnect attempt behavior, but do not imply that reconnection restores a room. A disconnect currently ends the room.
- Because client-to-server events have no acknowledgement callbacks, do not invent an acknowledged request contract. Use local pending state only, clear it on the corresponding snapshot/error/disconnect, and avoid duplicate submissions. Any client timeout must be a UI watchdog, not a claim about server transaction completion.

### 6.4 Position analysis (#analysis)

**Purpose:** analyze the current in-memory game position and explore engine candidate lines.

- Keep the board visible and make the analysis panel the primary companion surface.
- Show requested depth, completed depth, evaluation, best move, candidate lines, principal variation, node count and engine time where available.
- Label evaluation perspective correctly. API scores are side-to-move perspective; conversion to White/Black presentation must remain correct.
- Make candidate selection and variation preview obvious and reversible.
- Provide previous/next ply controls and a clear “Return to current position” action.
- Distinguish “no analysis yet”, “analyzing”, “analysis unavailable”, “analysis complete” and “stale result” states.
- Disable unsafe board interaction while a preview is active if that is existing behavior; explain why.
- Do not claim that the evaluation bar is live.
- Keep request cancellation and request identity/FEN matching. A response for an old FEN must never overwrite current analysis.

**Request profile**
- Manual analysis sends selected depth and may omit multiPv, in which case the server defaults to three lines.
- Keep the UI bounded by the server's allowed depth and MultiPV values.
- Show a friendly error for invalid request, unavailable/capacity and unexpected server errors. Do not display raw stack traces.

### 6.5 Move history (#history)

**Purpose:** review the current game's move sequence.

- Retain a dedicated history workspace without the board, as current behavior and tests specify.
- Display move numbers with White/Black moves in aligned columns.
- Use a clear empty state before the first move.
- Make long games scrollable without scrolling the whole page unexpectedly.
- If a move is selectable in a future iteration, it must be clear whether selection only navigates the display or changes the active board position. This plan does not add historical position navigation.
- Do not label this “Saved games” or suggest durable history.

### 6.6 Settings (#settings)

**Purpose:** configure preferences stored in the current browser.

- Player display name (maximum 24 characters, used for online room create/join).
- Default AI side.
- Existing AI rating presets and unrestricted maximum option.
- Position-analysis preference.
- Evaluation-bar visibility preference.
- Explain that these are local browser preferences, not an account/cloud profile.
- Show save behavior honestly: current settings are persisted automatically in localStorage; no server save action is required.
- Add reset-to-defaults only if exact defaults and confirmation behavior are explicitly specified and tested. It is not required for the first revamp.
- Ensure form labels, validation and focus states are accessible.

### 6.7 Promotion dialog

Treat promotion as a first-class interaction even though it appears during a game rather than as a route.

- Keep four explicit choices: Queen, Rook, Bishop, Knight.
- Dialog must have an accessible name, modal semantics, initial focus, focus containment, Escape handling and focus restoration.
- On touch screens, choices must be large enough and spaced to avoid accidental selection.
- Preserve stale FEN and game ID checks before applying the selected promotion.
- If a room update or navigation invalidates the pending promotion, close it without submitting an obsolete move.

---

## 7. Component and folder architecture

Use feature-oriented organization, but do not create a deep abstraction for every button. Keep components small when they own a coherent visual or interaction responsibility.

Proposed target structure:

~~~text
apps/web/src/
  app/
    App.tsx
    navigation/
      route.ts
      useAppRoute.ts
    layout/
      AppShell.tsx
      AppHeader.tsx
      PrimaryNavigation.tsx
      PageHeading.tsx
  features/
    game/
      components/
        ChessBoard.tsx
        BoardSquare.tsx
        BoardCoordinates.tsx
        BoardOverlays.tsx
        PlayerStrip.tsx
        GameStatus.tsx
        GameActionBar.tsx
        MoveHistoryList.tsx
        PromotionDialog.tsx
      hooks/
        useGameSession.ts
        useBoardInteraction.ts
      lib/
        boardCoordinates.ts
        gameStatus.ts
    ai/
      components/
        AiSetupPanel.tsx
        AiThinkingState.tsx
      hooks/
        useAiOpponent.ts
    online/
      components/
        OnlineLobby.tsx
        RoomHeader.tsx
        ConnectionStatus.tsx
        DrawOfferBanner.tsx
      hooks/
        useMultiplayerGame.ts
    analysis/
      components/
        AnalysisPanel.tsx
        AnalysisSummary.tsx
        CandidateLines.tsx
        VariationControls.tsx
      hooks/
        usePositionAnalysis.ts
      lib/
        evaluation.ts
    history/
      components/
        HistoryWorkspace.tsx
    settings/
      components/
        SettingsWorkspace.tsx
        PreferenceSwitch.tsx
  components/
    ui/
      Button.tsx
      IconButton.tsx
      Card.tsx
      Field.tsx
      StatusBadge.tsx
      Dialog.tsx
      EmptyState.tsx
      InlineAlert.tsx
  lib/
    api.ts
    aiRatings.ts
    undoGame.ts
  styles/
    tokens.css
    global.css
    layout.css
    components.css
    features/
      board.css
      game.css
      analysis.css
      online.css
      settings.css
~~~

This is a target map, not a requirement to create every file. Keep current paths until a component is actually extracted. Do not move server/shared code as part of frontend styling.

### 7.1 State ownership

| State category | Canonical owner |
|---|---|
| Current route/workspace | App navigation hook; independent of the active game session |
| Active game mode | The active-session discriminant (AI/Local/Online) is owned by the active-session coordinator; it is separate from the navigation route |
| AI/local position, PGN, result and move history | One game-session reducer/hook; no second writable FEN/PGN copy in page components |
| Online position, PGN, phase, result and move history | Multiplayer hook's latest authoritative `GameRoomSnapshot`; never mirrored into writable local game state |
| AI request lifecycle | AI coordinator; requests a move and dispatches a validated intent, but does not own canonical position |
| Manual analysis lifecycle | Analysis coordinator; owns transport/loading/error/result identity only, not game position |
| Candidate preview | Analysis/presentation state; derived from a base position and line, never canonical game state |
| Board selection/legal targets | Board-interaction hook; ephemeral interaction state, not game history or canonical position |
| User preferences | Settings state plus preference adapter |
| Pure board presentation | Derived readonly props; no duplicated mutable position |

### 7.2 Extraction sequence

1. Extract pure functions first: board coordinates, evaluation conversion/labels, game status formatting and route parsing.
2. Extract presentational components that receive props and callbacks only.
3. Extract feature hooks only after the component boundary is clear.
4. Keep game transitions in one identifiable place. Avoid multiple components mutating FEN/PGN independently.
5. Keep online snapshots separate from local/AI mutable state; do not mirror server room state into an optimistic local store.
6. Keep CSS close to feature ownership without introducing CSS Modules or a styling library unless needed.
7. Remove dead selectors only after confirming no component still uses them.

### 7.3 Component contracts

- **ChessBoard:** receives board position, orientation, selected square, legal targets, last move, check state, analysis overlays and a square-selection callback. It does not make network calls or own the canonical game.
- **GameActionBar:** receives allowed actions and pending/disabled state; emits intents only.
- **PlayerStrip:** receives player label, color, avatar/glyph, rating/descriptor and active-turn flag.
- **GameStatus:** receives a typed status model; does not infer game state from text.
- **MoveHistoryList:** receives normalized move records and optional active move; no persistence.
- **AnalysisPanel:** receives analysis data, depth, loading/error state and callbacks; does not own fetch transport.
- **OnlineLobby:** receives connection state, room state, error and command callbacks; does not bypass the multiplayer hook.
- **SettingsWorkspace:** receives typed preferences and change callbacks; persistence remains in a dedicated helper/hook.
- **PromotionDialog:** receives color and selection/cancel callbacks; validates freshness in the owning game session before applying.

---


## 7.4 SOLID architecture contract (mandatory implementation guardrails)

The folder tree above is illustrative. SOLID is not satisfied by creating many small files or hooks; it is satisfied when each unit has a coherent reason to change, narrow contracts and dependencies that point toward stable rules. Apply the principles pragmatically—do not introduce inheritance hierarchies, factories, service locators, a global store or a plugin architecture merely to demonstrate a pattern.

### S — Single Responsibility Principle

A unit should have one cohesive reason to change. Apply this at the level of state ownership and behavior, not by splitting every JSX fragment into a component.

- `App.tsx` becomes a composition root: resolve the current workspace, provide the app shell and render the appropriate page. It must not own chess transitions, network transport, analysis request orchestration, preference persistence or board interaction.
- The **game session** owns canonical local/AI game state and legal state transitions. It is the only writer of local/AI FEN, PGN, result and move history.
- The **AI opponent coordinator** owns when to request an engine move, cancellation, retry and stale-request identity. It dispatches a move intent/result to the game session; it must not maintain a second position or independently write FEN/PGN.
- The **analysis coordinator** owns manual analysis transport, cancellation, request identity, result and error state. It must not mutate the canonical game session. Candidate preview is derived from the selected analysis line and base position.
- The **multiplayer adapter/hook** owns the socket lifecycle, event subscriptions, connection state, room snapshot and command emission. The server snapshot is its only canonical online position.
- The **settings adapter/hook** owns preference validation and persistence. Settings UI renders values and emits changes; it does not access localStorage directly.
- The **board-interaction hook** owns ephemeral square selection, legal-target presentation and interaction state. It does not own game rules or commit moves.
- Presentational components render typed props and emit intents. They do not fetch, persist, construct sockets, mutate the game or derive hidden business rules.

**Important source-specific correction:** the current app has both a workspace `page` and a game `mode`, and it currently copies room FEN/PGN into local state while also deriving the displayed game from the room snapshot. Do not mechanically collapse page and mode: Analysis/History/Settings can be open while a game session remains active. Instead, explicitly model (1) current workspace and (2) active game session as separate concepts, then eliminate duplicated writable position state. For AI/local, one session state is canonical. For Online, `GameRoomSnapshot` is canonical and the UI derives board/history from it without copying its FEN/PGN into another writable store.

### O — Open/Closed Principle

Keep stable behavior closed to unrelated modification while allowing new presentation or mode-specific behavior to be added through clear composition seams.

- Use a discriminated union or typed capability model for AI, Local and Online actions. A component should not receive a bag of unrelated optional callbacks and infer its mode from missing values.
- Share stable board, player, status and move-history presentation. Keep AI-only controls in the AI feature and room-only controls in Online.
- Keep mode-specific orchestration behind feature boundaries. Adding a new mode should not require editing chess-square rendering, settings persistence and API transport together.
- Do not build a generic strategy/plugin registry for the current three modes. A small explicit composition/switch at the page boundary is acceptable; OCP does not mean forbidding all modification.

### L — Liskov Substitution Principle

The design currently does not need class inheritance or a polymorphic widget hierarchy. Do not add either without a concrete use case.

- Shared UI controls must preserve the native semantics of the element they wrap. A Button remains a real `button`, forwards relevant native attributes, respects `disabled`, and does not silently change keyboard or form-submit behavior.
- Do not create one generic control that sometimes renders a button, link, switch or menu item while pretending those controls are interchangeable. Use distinct semantic components.
- AI, Local and Online must be substitutable only at the level of genuinely common capabilities (board rendering, status display, player display); do not force unsupported actions such as online undo into a shared interface.
- A presentational component must not assume callbacks always succeed synchronously. Pending/error state belongs to the owning feature and is reflected through props.

### I — Interface Segregation Principle

Keep contracts as small as the consumer's responsibility requires.

- `ChessBoard` must not become a kitchen-sink interface. Group its inputs into stable, readonly concepts such as position/orientation, interaction state and annotations/overlays; split square rendering and overlay rendering where doing so reduces coupling.
- `BoardSquare` receives only the piece, coordinate/accessible label, square state and activation callback it needs—not API, analysis response, room snapshot or settings objects.
- `GameActionBar` receives a mode-specific capability/action model. It must not accept every possible callback as optional and then infer which mode it is in.
- `PlayerStrip` receives a compact player-view model; do not make it understand AI rating persistence, online socket identity and local-player turn rules.
- `AnalysisPanel` receives analysis view state and callbacks, not the entire game session or transport client.
- Keep shared types focused. Do not pass a giant `AppState` object through the component tree.

### D — Dependency Inversion Principle

High-level user workflows should depend on stable feature contracts, not low-level browser or transport details.

- Page and presentation components depend on typed props/callbacks, not `fetch`, `localStorage`, `socket.io-client` or `window.location`.
- Keep browser hash navigation behind the navigation module; keep HTTP URL/error/cancellation details behind the API client; keep Socket.IO event wiring behind the multiplayer adapter; keep storage reads/writes behind a preference adapter.
- Feature coordinators may depend on small typed functions/ports (for example, request analysis, submit/receive room commands, read/write preferences). Use direct functions where sufficient; do not introduce an IoC container or abstraction layer with no second implementation or testing benefit.
- Depend on `@king-chess/shared` contracts at transport boundaries. Do not duplicate request/event payload types in feature components.
- Pure domain/presentation helpers must not import React, browser globals, network clients or socket libraries.

### Canonical state model and allowed dependency direction

The implementation should preserve this one-way dependency shape:

```text
App composition / route
        |
        v
Workspace pages (AI / Local / Online / Analysis / History / Settings)
        |
        +--> feature coordinators/hooks
        |        |
        |        +--> typed API / multiplayer / preference adapters
        |        |
        |        +--> canonical game-session transitions (AI/Local only)
        |
        v
Presentational components (board, player, status, panels, controls)
        |
        v
Pure view/domain helpers
```

The diagram is a conceptual boundary map, not a requirement that every call literally flows through every layer. Avoid circular imports. Pure helpers should sit at the bottom; transport adapters should not import page components.

### State invariants

1. Workspace navigation and active game mode are distinct state dimensions.
2. Exactly one owner can commit AI/local game transitions.
3. Online position, PGN, phase, result and move history are derived from the latest matching server snapshot.
4. Analysis results and candidate previews never write canonical game state.
5. Board selection/legal-target state is ephemeral and reset when its base position changes.
6. A stale AI or analysis response cannot commit against a newer session generation/FEN.
7. Settings UI never reads or writes browser storage directly.
8. No component infers mode or permissions from a missing optional callback; capabilities are explicit and typed.

### SOLID-focused review tests

- Unit-test the local/AI session transition reducer independently of React and transport.
- Test AI coordinator cancellation and stale-session rejection with a fake analysis client; verify only the session owner commits the move.
- Test analysis coordinator cancellation and stale-FEN rejection without rendering the board.
- Test multiplayer adapter event mapping and ensure only server snapshots change online position.
- Test preference adapter with malformed values and storage throwing/unavailable.
- Test shared board rendering with fixtures, without mounting API, socket or settings providers.
- Test each mode's action capabilities so unsupported actions are absent rather than merely hidden by CSS.
- Add an architecture-boundary check only if imports begin to cross feature boundaries; prefer a small lint/test rule over a new architecture dependency.

---


## 8. API and Socket.IO compatibility contract

No endpoint, event, payload or server behavior changes are authorized by this plan. The implementation must consume shared types from @king-chess/shared and keep runtime error handling defensive.

### 8.1 HTTP contract

#### GET /api/health

- Use only as API liveness/configuration.
- UI wording should be “API connected” or “API unavailable”.
- Do not call it Stockfish health/readiness.

#### POST /api/analysis

Request:

~~~ts
interface AnalysisRequest {
  fen: string;
  depth?: number;   // integer 1..22; default 15
  elo?: number;     // integer 1320..3190 when supplied
  multiPv?: number; // integer 1..5; default 3
}
~~~

Current behavior:
- AI move requests use depth 22, multiPv: 1 and optional elo.
- Manual analysis uses selected depth and omits MultiPV, relying on server default 3.
- Server rejects malformed body, invalid/too-long FEN, terminal position and invalid depth/Elo/MultiPV.
- Response includes normalized FEN, best move, score, depth, nodes, time, principal variation and candidate lines.
- Score perspective is side-to-move; presentation conversion is mandatory.
- Route maps invalid input to HTTP 400, engine/capacity unavailability to HTTP 503 and unexpected errors to HTTP 500. A disconnected request can be aborted.

UI requirements:
- Keep the FEN associated with each request.
- Keep AbortController cancellation and request identity checks.
- Ignore stale success and stale error responses.
- Keep a visible pending state and a retry path after recoverable errors.
- Never fabricate a score or best move when the engine is unavailable.
- Do not display raw internal server exception details.

### 8.2 Socket.IO contract

Client to server:
- game:create — { username }
- game:join — { gameId, username }
- game:move — { gameId, from, to, promotion? }
- game:draw-offer
- game:draw-response — { accept }
- game:resign
- game:leave

Server to client:
- game:created — initial room snapshot
- game:joined — joined room snapshot
- game:state — authoritative updated snapshot
- game:error — { code, message }
- game:ended — { gameId, reason }, reason is player-left or player-disconnected

Snapshot includes game ID, phase, FEN, turn, board, status, result, draw offer, PGN, move history and player seats.

**Rules that must not regress**
1. The first player is White; second player is Black.
2. The server validates room membership, turn, payload, promotion and move legality.
3. Online position changes only after an authoritative snapshot.
4. A room in waiting phase cannot make a move.
5. Finished games cannot accept new moves/draw/resign commands.
6. Draw offers require the other player to respond.
7. Leaving/disconnecting ends the room under current behavior.
8. There is no acknowledgement callback contract. Do not assume emit means success.
9. Do not add optimistic room state or client-only rules that can disagree with the server.

### 8.3 Local browser storage

Preserve current keys unless a migration is deliberately specified and tested:

- king-chess.player-name
- king-chess.ai-rating
- king-chess.ai-color
- king-chess.analysis-enabled
- king-chess.eval-bar-enabled

Use existing parsing/validation for AI rating. Never trust arbitrary localStorage values without normalization. The app must continue to work when localStorage is unavailable or malformed; add a guarded storage adapter if implementation reveals browser privacy modes throw on access.

---

## 9. Interaction, accessibility and responsive requirements

### 9.1 Accessibility baseline

Target WCAG 2.2 AA for the redesigned UI.

- Semantic landmarks: header, navigation, main, sections and correctly ordered headings.
- Every button has a meaningful accessible name; icon-only buttons require explicit labels and tooltips are supplementary only.
- Navigation exposes current page using aria-current or equivalent state.
- Switches expose role=switch and aria-checked, or use native checkbox controls.
- Form fields have persistent labels; placeholders are not labels.
- Errors use role=alert or an appropriate live region without announcing every render.
- Async statuses use polite live announcements; avoid noisy repeated updates.
- Focus is always visible and not hidden beneath sticky headers.
- Dialogs manage initial focus, focus containment, Escape behavior and focus restoration.
- Board squares remain keyboard-operable native buttons with meaningful accessible labels.
- Do not require color perception to identify selected squares, check or legal move targets.
- Respect reduced motion and browser zoom.
- Text remains usable at 200% zoom without loss of essential functionality.

### 9.2 Touch and pointer

- Target at least 44×44 CSS px for primary touch controls where layout allows.
- Keep adjacent destructive and non-destructive actions separated.
- Do not require hover.
- Keep drag-and-drop optional; click/tap-to-select and click/tap-to-move remains supported.
- Prevent accidental page horizontal scroll at 320px viewport width.
- Ensure board squares are large enough to tap accurately on small devices.

### 9.3 Responsive verification matrix

| Class | Viewport widths |
|---|---|
| Small phone | 320, 360 |
| Common phone | 375, 390, 430 |
| Large phone / small tablet | 600 |
| Tablet | 768, 900 |
| Laptop | 1024, 1280 |
| Desktop | 1440, 1920 |

At each width check:
- no horizontal page overflow;
- board remains square and fully visible;
- no clipped action buttons or dialogs;
- navigation remains usable;
- text does not overlap or become unreadable;
- player labels and turn status remain visible;
- online invite code and form controls remain usable;
- analysis lines wrap safely;
- settings fields remain aligned and labels readable.

Also test landscape and portrait phone orientations.

---

## 10. Performance and implementation constraints

- Preserve the existing lightweight dependency footprint.
- Do not add a full component framework or icon library unless a measured requirement justifies it.
- Avoid unnecessary rerenders of all 64 board squares when only a side panel changes. Use component boundaries and memoization only where profiling or render traces justify it.
- Keep expensive chess.js position derivation in memoized selectors/hooks where it is actually reused.
- Do not rebuild a Chess instance independently in multiple visual components.
- Avoid unnecessary socket connections in AI/local sessions; assess lazy connection as a scoped multiplayer lifecycle improvement.
- Avoid loading large images or remote fonts for decorative purposes.
- Use local assets where assets are required.
- Keep SVG overlays bounded to the board and pointer-transparent by default.
- Ensure CSS does not force layout thrashing or animate expensive properties unnecessarily.
- Measure production bundle size before/after; explain any meaningful increase.
- Keep API request cancellation and engine queue limits intact. UI changes must not create duplicate analysis requests.

---

## 11. Testing and verification strategy

The redesign is not complete when it looks correct in one screenshot. It is complete only when existing behavior and new UI states are verified.

### 11.1 Existing automated checks

Run on each implementation PR:
- pnpm typecheck
- pnpm build
- pnpm test
- python -m unittest discover -s tests -p 'test_*.py' -v

CI uses Node 22, pnpm workspaces, Playwright Chromium and the Python browser-test suite. Do not weaken or remove current checks to make the redesign pass.

### 11.2 Functional regression matrix

| Area | Required scenarios |
|---|---|
| Routing | Six direct routes, unknown route fallback, browser back/forward, home link |
| AI White | Legal human move, engine reply, status update |
| AI Black | Engine opening move, legal human reply |
| AI strength | Every existing preset and unrestricted option; persisted value reload |
| Undo | AI White and AI Black undo full human/engine turn; local undo exactly one ply; no-history disabled |
| Local | Both sides move, board flip, move history, draw, resign, reset |
| Promotion | Queen/Rook/Bishop/Knight, cancel, stale position, stale room ID |
| Analysis | Disabled state, manual request, depth boundaries, candidate lines, preview, return to position |
| Analysis races | Position changes during request, route changes, repeated requests, cancellation, stale error/success |
| Evaluation | Positive/negative centipawns, mate score, side-to-move White/Black conversion, no score |
| Online | Create room, join room, waiting, both player turns, authoritative snapshots |
| Online rejection | Invalid code, full room, not-your-turn, illegal move, invalid promotion |
| Online draw | Offer, accept, decline, offer cleared after move |
| Online end | Resign, leave, opponent leaves, disconnect, server unavailable |
| Settings | Name length/trim, AI color, AI strength, analysis toggle, evaluation toggle, reload persistence |
| Health | API live, API unavailable, do not label engine ready |
| Storage | Missing/malformed values and storage access failure handling |

### 11.3 Visual and interaction checks

- Capture screenshots for every workspace at representative desktop, tablet and phone widths.
- Verify board scale, player labels, primary actions, side panels, page title and nav states.
- Verify focus order and keyboard navigation without a mouse.
- Verify promotion dialog and all online form states with keyboard.
- Verify 200% zoom and reduced-motion mode.
- Verify error, empty, loading, waiting, active and completed states—not only happy paths.
- Run at least one real two-browser online session against a local API after implementation; mocks alone are insufficient for final multiplayer sign-off.
- Check browser console for React warnings, key warnings, unhandled promise rejections and failed asset loads.

### 11.4 Visual regression discipline

Use a fixed set of deterministic positions/FENs and known UI states. Avoid snapshot tests that depend on live Stockfish timing or live network availability. Mock API responses for visual tests; retain separate integration tests against the real server. Review screenshots at native scale, not only as thumbnails.

---

## 12. Phased implementation plan

Each phase should be a separate focused PR or clearly isolated commit series. Do not begin a later phase while the current phase has unresolved functional regressions.

### Phase 0 — Design foundation and baseline

**Deliverables**
- Confirm page information architecture and visual direction.
- Establish CSS tokens, typography scale, spacing, radii, surface and focus styles.
- Capture baseline screenshots for all six workspaces.
- Inventory repeated interaction patterns; create a shared primitive only when at least two real consumers need the same semantics and behavior. Keep one-off controls local rather than abstracting speculatively.
- Add/adjust visual test fixtures and responsive viewport matrix.

**Exit criteria**
- Tokens are used consistently.
- No gameplay logic changes.
- Existing route and behavior tests pass.
- Baseline and proposed screenshots can be compared.

### Phase 1 — App shell and navigation

**Deliverables**
- Extract hash route parsing/navigation to a small module/hook.
- Build AppShell, header, navigation, page heading and status indicator.
- Improve desktop/mobile navigation layout and active states.
- Preserve direct links, browser history and unknown-route fallback.

**Exit criteria**
- All six routes behave identically to baseline.
- No route causes unintended room state changes.
- Keyboard navigation and mobile nav are verified.

### Phase 2 — Shared board and game workspace

**Deliverables**
- Define the AI/Local game-session state model and one transition reducer/hook; make it the only writer of local/AI FEN, PGN, result and move history.
- Extract ChessBoard, BoardSquare, PlayerStrip, GameStatus and GameActionBar as presentational units.
- Establish board palette, coordinate system, selected/legal/capture/last-move/check states.
- Move AI request timing, cancellation, retry and stale-session checks into an AI coordinator that dispatches move intents to the session owner.
- Keep board selection/legal targets ephemeral in a board-interaction hook; it must not commit moves.
- Improve AI and local mode setup and controls.
- Preserve undo, reset, draw, resign, board flip, promotion and AI move lifecycle.
- Validate piece glyph rendering; decide whether local SVG assets are needed.

**Exit criteria**
- AI White/Black and local gameplay regression matrix passes.
- Reducer/session transitions are unit-tested independently of React and transport; stale AI responses cannot commit to a newer session generation.
- Board remains square and accessible at every target viewport.
- No state mutation is hidden inside presentational components.

### Phase 3 — Online multiplayer workspace

**Deliverables**
- Extract OnlineLobby, RoomHeader, ConnectionStatus and DrawOfferBanner.
- Design lobby, waiting, active, pending draw, error, disconnect and ended states.
- Add clear copy-invite feedback and leave/resign separation.
- Evaluate and, if safe, implement lazy socket connection without changing the wire protocol.
- Preserve authoritative snapshots and server validation.

**Exit criteria**
- Two-browser real-server session passes.
- No optimistic position updates.
- Create/join errors and disconnects are understandable.
- No false reconnect/resume affordance.

### Phase 4 — Analysis, variation preview and history

**Deliverables**
- Extract analysis request lifecycle into a dedicated hook.
- Extract evaluation conversion, analysis summary, candidate list and variation controls.
- Redesign dedicated Analysis and History workspaces.
- Preserve side-to-move score conversion, MultiPV behavior, request cancellation and stale-response protection.
- Clearly label last-analysis evaluation behavior.

**Exit criteria**
- Analysis race/cancellation matrix passes.
- Candidate preview never mutates actual game FEN/PGN.
- History remains a current-session move list, not a fake persistent archive.

### Phase 5 — Settings and interaction polish

**Deliverables**
- Redesign settings form and preference controls.
- Put localStorage access, validation and failure handling behind a typed preference adapter; settings components only receive values and emit changes.
- Preserve localStorage keys and parsing.
- Polish empty/error/loading/confirmation states.
- Complete dialog focus management and keyboard support.
- Remove obsolete CSS only after selector usage is verified.

**Exit criteria**
- Preferences persist across reloads.
- Malformed settings do not crash the app.
- Accessibility and responsive checks pass.

### Phase 6 — Production hardening and release readiness

**Deliverables**
- Full automated test run and two-browser smoke test.
- Responsive screenshot review at all required widths.
- Accessibility review and keyboard-only pass.
- Bundle-size comparison and render profiling for board interactions.
- Verify no backend/shared contract changes.
- Update README and architecture documentation only where behavior actually changed.
- Prepare a deployment checklist; do not deploy until explicitly authorized.

**Exit criteria**
- All acceptance criteria in Section 13 pass.
- CI is green.
- No unresolved P0/P1 regressions.
- Final diff is reviewed for dead code, CSS leakage, unnecessary dependencies and accidental API changes.

---

## 13. Definition of done and acceptance criteria

The revamp is accepted only when all of the following are true:

### Product behavior
- [ ] All six routes remain stable and deep-linkable.
- [ ] AI plays correctly as both colors; engine opening move works when human is Black.
- [ ] AI undo and local undo retain their distinct semantics.
- [ ] Promotion works for all four choices and cannot submit against stale state.
- [ ] Local draw/resign/reset semantics remain correct.
- [ ] Online board updates only from authoritative server snapshots.
- [ ] Online create/join/move/draw/resign/leave and disconnect behavior remain correct.
- [ ] Analysis, candidate lines and preview remain non-destructive.
- [ ] Evaluation is converted from side-to-move perspective correctly.
- [ ] Settings persist under the existing browser storage contract.
- [ ] Accounts remain disabled.

### UX and visual quality
- [ ] Board is the primary focal point on Play.
- [ ] Primary, secondary and destructive actions are visually distinct.
- [ ] No essential text is too small to read on mobile.
- [ ] No horizontal page overflow at 320px or larger target widths.
- [ ] All dialogs, fields and actions are usable on touch and keyboard.
- [ ] Empty, pending, success, error, waiting and completed states are designed.
- [ ] API health and engine readiness are not conflated.
- [ ] No false claims about persistent history or multiplayer recovery.

### Engineering quality
- [ ] Feature components are presentational where specified and have narrow contracts.
- [ ] Game/session state has a single identifiable owner.
- [ ] No duplicate source of truth for online room state.
- [ ] No unnecessary global state or UI framework dependency.
- [ ] CSS tokens and feature styles are organized and dead selectors removed safely.
- [ ] Existing tests remain enabled and new regression tests cover any changed behavior.
- [ ] Typecheck, build, server tests and browser tests pass in CI.
- [ ] Production bundle and board render behavior have been checked.
- [ ] No backend contract changes are hidden in the frontend PR.
- [ ] No production deployment occurs without explicit approval.

---

## 14. Risk register and mitigations

| Risk | Severity | Mitigation |
|---|---|---|
| Refactor changes game state timing | Critical | Extract presentation first; preserve handlers; run behavior matrix after each extraction |
| Online UI assumes emit succeeded | Critical | Snapshot remains authoritative; handle game:error; never optimistically commit |
| Stale AI/analysis response updates new position | Critical | Preserve AbortController, request IDs, FEN/game identity guards |
| Evaluation sign is reversed | High | Unit-test centipawn and mate conversion for both side-to-move colors |
| Promotion submits against changed game | High | Preserve FEN and game ID freshness checks |
| Mobile board becomes too small | High | Board-first mobile layout and screenshot review at 320/360/375/430px |
| Board glyphs differ by platform | Medium | Cross-platform validation; bundle licensed SVG set only if needed |
| Lazy socket connection changes lifecycle | High | Separate phase, test enter/leave/re-enter and disconnect behavior; no protocol change |
| Accessibility regresses during custom UI work | High | Native controls, keyboard pass, focus tests, contrast audit |
| CSS cleanup removes active styles | Medium | Search selectors and verify each route before deletion |
| New dependencies inflate bundle/maintenance | Medium | No dependency by default; require measured justification |
| UI promises unsupported product behavior | High | Product-truthfulness checklist and explicit non-goals |

### Rollback strategy

Each phase should be independently revertible. Keep previous route behavior and game/session handlers intact until the replacement has passed tests. Avoid a big-bang branch that requires all phases to land together. If a phase causes a gameplay regression, revert that phase rather than patching unrelated later phases around it.

---

## 15. Implementation review checklist

Before opening each implementation PR, answer:

1. Which user-visible workflow is changing?
2. Which existing behavior is intentionally unchanged?
3. Which component owns the state after this change?
4. Does the change alter an HTTP or Socket.IO contract? If yes, stop and request a separate backend/protocol plan.
5. Does the UI make a claim the backend cannot guarantee?
6. What are the loading, empty, error, disabled and completed states?
7. How does it behave at 320px, 375px, 768px and 1440px?
8. Can the workflow be completed with keyboard only?
9. Which existing regression tests cover it?
10. What new test is needed?
11. Did the change introduce a dependency, duplicated state or CSS override?
12. Can the phase be reverted without losing unrelated work?

---


## 15.1 SOLID review checklist

Before accepting an implementation phase, answer all of the following:

- [ ] **SRP:** Can each state owner and coordinator be described in one sentence? Does any component own both presentation and transport/persistence/game transitions?
- [ ] **OCP:** Can a mode-specific UI change be made without editing unrelated board, analysis, settings and transport modules? Are explicit mode branches confined to composition/capability boundaries?
- [ ] **LSP:** Do shared controls preserve native HTML semantics and behavior? Are unsupported capabilities excluded instead of simulated?
- [ ] **ISP:** Does each component receive only the data/actions it uses? Are optional callback bags and giant app-state props avoided?
- [ ] **DIP:** Do pages/components depend on feature contracts rather than browser globals and transport implementations? Are abstractions justified by isolation/testing rather than ceremony?
- [ ] **State integrity:** Is there exactly one canonical writer for each piece of state, with online snapshots and analysis previews kept distinct?
- [ ] **Testability:** Can domain transitions, coordinators and adapters be tested without mounting the entire application?



## 16. Planning verification passes

The plan was rechecked through the following review passes before being made available for implementation:

### Pass A — Source-to-plan traceability
- Verified that the six planned workspaces correspond to current route values.
- Verified current app shell, board, history, settings, analysis and multiplayer UI entry points.
- Checked that proposed component boundaries map to responsibilities currently concentrated in App.tsx.
- Avoided claiming that a full router or state library is already present.

### Pass B — Contract compatibility
- Cross-checked shared TypeScript request/response and event types.
- Cross-checked analysis validation bounds and defaults in AnalysisService.
- Cross-checked route error mapping in the Fastify analysis adapter.
- Cross-checked server room creation, joining, move validation, draw, resign, leave and disconnect behavior.
- Explicitly prohibited optimistic online state and invented Socket.IO acknowledgements.

### Pass C — Regression protection
- Mapped AI White/Black behavior, undo semantics, promotion freshness, analysis cancellation, evaluation perspective and route synchronization to current source/tests.
- Included current Playwright and Node test commands.
- Added explicit test cases for happy paths and failure/race conditions.

### Pass D — UX and accessibility
- Reviewed mobile layout constraints and current focus styling.
- Added keyboard, screen-reader, focus management, zoom, reduced-motion, contrast and touch requirements.
- Required screenshots and state coverage across the responsive matrix.

### Pass E — Scope and release control
- Excluded accounts, persistence, matchmaking, reconnect/resume, new engine and backend changes.
- Required incremental, independently revertible phases.
- Kept deployment outside the PR's authorization.

### Pass F — Final implementation-readiness check
The plan defines product scope, current baseline, route model, visual language, six screen specifications, component contracts, state ownership, HTTP and Socket.IO invariants, accessibility, responsive matrix, performance constraints, test matrix, implementation phases, exit criteria, risks, rollback and review checklist.

### Pass G — SOLID review and source-specific state audit
- Re-read the complete plan, including the screen specifications, state ownership, component contracts and SOLID addendum, against all five principles.
- Compared the proposed state ownership and hook boundaries with the current 717-line App.tsx and current multiplayer hook.
- Identified and resolved the ambiguous AI/local position owner, duplicated online FEN/PGN state risk, and distinction between current workspace and active game mode.
- Added explicit SRP/OCP/LSP/ISP/DIP guardrails, dependency direction, canonical-state invariants and test expectations.
- Explicitly rejected unnecessary inheritance, generic polymorphic controls, plugin registries, IoC containers and global state frameworks.

The plan is now an implementation-ready architectural contract subject to the evidence gates in its acceptance criteria. Implementation must not assume that naming a hook or splitting a file automatically satisfies SOLID. Any newly discovered source behavior or product requirement must be recorded as a plan amendment before changing scope.

---

## 17. Final recommendation

Approve this plan as the implementation contract for the frontend revamp. Implement it in the phases above, beginning with design tokens and the app shell, then the shared board/game workspace. Preserve the current product's strengths and reliability fixes; improve the presentation and boundaries around them rather than replacing the foundations.

This document does not implement the redesign, modify server behavior, alter shared contracts, merge code or deploy services.
