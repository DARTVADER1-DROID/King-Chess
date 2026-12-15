# Web client design

Direction: modern, dark, sleek, equally good on a phone and on a desktop. Built with Tailwind CSS v4 on top of
the existing React app. The logic (hooks, reducer, navigation, protocol) is unchanged by the redesign; only the
presentation layer was replaced.

## Idea
A tournament hall at night. A blue-black room, ivory text, slate panels, and **one** warm signal colour that
only ever means "this is live": the running clock, the side to move, the primary action. The clocks are the loud
element (large condensed digits, lit while running, red in the last twenty seconds); everything else stays quiet.

## Tokens (`src/index.css`, `@theme`)
| Token | Value | Use |
|---|---|---|
| `night` | `#0f1318` | page background |
| `panel`, `raised` | `#151a21`, `#1d242d` | surfaces, controls |
| `ivory`, `mute` | `#ece6d6`, `#8d97a6` | text, secondary text |
| `signal` | `#f0b35a` | live state and primary action |
| `danger`, `ok` | `#e5736b`, `#7fc8a9` | errors and resignation, connected |
| `board-light`, `board-dark` | `#d9d2bf`, `#55657f` | squares |

Type: DM Sans for the interface, Anton for the wordmark, page titles and clock digits. Both are subset and
self-hosted from `src/assets/fonts` (SIL OFL licences included); nothing is fetched from a font CDN. Clock digits
sit in fixed-width cells so the face never jitters while it ticks.

Pieces are a custom flat set drawn for the app (`components/Pieces.tsx`), so the board looks the same on every
device instead of depending on system chess glyphs.

## Layout
* **Phones and tablets (below 1024px):** top bar with the wordmark and connection state, the board at full
  width (capped at 40rem on tablets) with a player strip above and below it, one row of game actions, then the
  game panel (status, opponent settings, moves). Navigation is a six-tab bar fixed to the bottom, with safe-area
  padding for notched devices.
* **Desktop (1024px and up):** a fixed left rail for navigation and connection state, the board sized to the
  window height so it never needs scrolling, and a single right-hand panel whose sections are separated by
  hairlines rather than stacked cards.
* The online page shows only the lobby until a game exists, instead of an empty board.
* Touch targets are at least 44px; focus rings are visible; motion is switched off for
  `prefers-reduced-motion`.

## Copy
Plain sentences, sentence case, no decorative separators ("Checkmate. White wins." rather than
"Checkmate · White wins"). Raw server messages are normalised by `lib/text.ts`.

## Components
`AppShell` (rail, top bar, tab bar), `Board` and `Pieces`, `PlayerStrip`, `Clock`/`ClockFace`, `ActionBar`,
`Banners`, `EvaluationBar`, `MoveList`, `OnlinePanel`, `AnalysisPanel`, `PlayerSettings`, and the primitives in
`components/ui` (`Button`, `Controls` with `Field`, `Segmented`, `Switch`, `Section`, `Panel`, and `icons`).
Highlight colours on the board are solid values chosen per square colour (translucent overlays turn muddy on
the slate squares).

## Screenshots
Taken from the real app against the real server (`docs/screenshots`): desktop computer game, online game with clocks,
analysis with arrows, the promotion dialog, and the phone layout. The computer's replies in these shots come from the
scriptable fake engine used by the tests, so its moves look arbitrary.

## How it was checked
The stylesheet was compiled with the real Tailwind 4.3 compiler, the real application was bundled and run in
headless Chromium against the real C++ server (with the scriptable fake engine), and screens were reviewed at
390x844, 820x1180 and 1440x900: computer game (selection, replies, thinking, engine error), pass and play
(promotion dialog), online game (lobby, waiting, live clocks, resignation and rematch), analysis (arrows,
evaluation bar), settings. A script confirmed that every class used in the components produces CSS.
Not covered: Safari and Firefox, real `chess.js` (a stand-in with the same API was used for the preview), a
real Stockfish, and a `vite build`.
