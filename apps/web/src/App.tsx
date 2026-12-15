import { useCallback, useEffect, useMemo, useRef, useState } from "react";
import { Chess, type Square } from "chess.js";
import type { Color } from "./protocol.generated.js";
import { useGameConnection } from "./hooks/useGameConnection.js";
import { useLocalGame } from "./hooks/useLocalGame.js";
import Board, { type BoardArrow, type PromotionPiece } from "./components/Board.js";
import Clock from "./components/Clock.js";
import EvaluationBar from "./components/EvaluationBar.js";
import PlayerSettings from "./components/PlayerSettings.js";
import OnlinePanel from "./components/OnlinePanel.js";
import AnalysisPanel, { type ShownAnalysis } from "./components/AnalysisPanel.js";
import MoveList from "./components/MoveList.js";
import AppShell from "./components/AppShell.js";
import PlayerStrip from "./components/PlayerStrip.js";
import ActionBar, { type ActionItem } from "./components/ActionBar.js";
import Banners, { type BannerItem } from "./components/Banners.js";
import Button from "./components/ui/Button.js";
import { Panel, Section, Segmented } from "./components/ui/Controls.js";
import { AI_RATING_OPTIONS } from "./lib/aiRatings.js";
import { evaluationBar, type Turn } from "./lib/evaluation.js";
import { samePosition } from "./lib/fen.js";
import { describeResult } from "./lib/gameState.js";
import { boardLabels } from "./lib/labels.js";
import { initialMode, isPlayPage, parseHash, planTransition, type Page, type PlayMode } from "./lib/navigation.js";
import { local, readBool } from "./lib/storage.js";
import { engineErrorText, sentence } from "./lib/text.js";

const HEADINGS: Record<Page, { title: string; subtitle: string }> = {
  ai: { title: "Play the computer", subtitle: "Pick a side and a strength, then play Stockfish." },
  local: { title: "Pass and play", subtitle: "Two players, one board. Take turns on this device." },
  online: { title: "Play online", subtitle: "Create a game and share the code, or join a friend's game." },
  analysis: { title: "Analysis", subtitle: "Ask the engine about the position on the board." },
  history: { title: "Moves", subtitle: "Every move of the current game." },
  settings: { title: "Settings", subtitle: "Your name, bot strength and analysis options." }
};

function readHumanColor(): Color {
  const saved = local.get("king-chess.human-color");
  if (saved === "white" || saved === "black") return saved;
  return local.get("king-chess.ai-color") === "w" ? "black" : "white";  // older versions stored the AI's colour
}
function readRating(): number | null {
  const saved = local.get("king-chess.ai-rating");
  if (saved === "max") return null;
  return saved && Number.isInteger(Number(saved)) ? Number(saved) : 1500;
}

const toTurn = (c: "w" | "b"): Turn => (c === "w" ? "white" : "black");
const shortColor = (c: Color): "w" | "b" => (c === "white" ? "w" : "b");

export default function App() {
  const conn = useGameConnection();
  const localGame = useLocalGame();
  const room = conn.session.room;

  // ---- preferences -------------------------------------------------------
  const [username, setUsername] = useState(() => local.get("king-chess.player-name") ?? "Player");
  const [humanColor, setHumanColor] = useState<Color>(readHumanColor);
  const [aiRating, setAiRating] = useState<number | null>(readRating);
  const [analysisEnabled, setAnalysisEnabled] = useState(() => readBool(local, "king-chess.analysis-enabled", true));
  const [evaluationBarEnabled, setEvaluationBarEnabled] = useState(() => readBool(local, "king-chess.eval-bar-enabled", true));
  useEffect(() => { local.set("king-chess.player-name", username); }, [username]);
  useEffect(() => { local.set("king-chess.human-color", humanColor); }, [humanColor]);
  useEffect(() => { local.set("king-chess.ai-rating", aiRating === null ? "max" : String(aiRating)); }, [aiRating]);
  useEffect(() => { local.set("king-chess.analysis-enabled", String(analysisEnabled)); }, [analysisEnabled]);
  useEffect(() => { local.set("king-chess.eval-bar-enabled", String(evaluationBarEnabled)); }, [evaluationBarEnabled]);

  // ---- navigation (CLI-03, CLI-09, CLI-10) --------------------------------
  const [page, setPage] = useState<Page>(() => parseHash(window.location.hash));
  const [mode, setMode] = useState<PlayMode>(() => initialMode(window.location.hash));
  const [flipped, setFlipped] = useState(() => humanColor === "black" && initialMode(window.location.hash) === "ai");
  const [selected, setSelected] = useState<Square | null>(null);
  const [pendingPromotion, setPendingPromotion] = useState<{ from: Square; to: Square } | null>(null);

  const activeRoom = room && ((mode === "ai" && room.mode === "engine") || (mode === "online" && room.mode === "online")) ? room : null;
  const gameInProgress = localGame.inProgress || (!!room && (room.state === "waiting" || (room.state === "active" && room.ply > 0)));

  const [aiStartToken, setAiStartToken] = useState(1);
  const startedToken = useRef(0);

  const leaveEverything = useCallback(() => {
    if (conn.session.room || conn.session.seat) conn.leave();
    localGame.reset();
    setSelected(null);
    setPendingPromotion(null);
  }, [conn, localGame]);

  const goTo = useCallback((target: Page, fromHash = false) => {
    const t = planTransition({ mode, gameInProgress }, target);
    if (t.needsConfirm && !window.confirm("Leave the current game? It will be lost.")) {
      if (fromHash) window.location.hash = page;  // undo a Back/Forward navigation the user cancelled
      return;
    }
    if (t.resetGame) {
      leaveEverything();
      setFlipped(t.mode === "ai" && humanColor === "black");
      if (t.mode === "ai") setAiStartToken(n => n + 1);
    }
    setMode(t.mode);
    setPage(t.page);
    if (window.location.hash !== `#${target}`) window.location.hash = target;
  }, [mode, page, gameInProgress, leaveEverything, humanColor]);

  useEffect(() => {
    const onHash = () => goTo(parseHash(window.location.hash), true);
    window.addEventListener("hashchange", onHash);
    return () => window.removeEventListener("hashchange", onHash);
  }, [goTo]);

  // a resumed game (after a reload or a dropped connection) brings the right page back
  useEffect(() => {
    if (!room) return;
    const target: PlayMode = room.mode === "engine" ? "ai" : "online";
    if (isPlayPage(page) && page !== target) {
      setMode(target);
      setPage(target);
      window.location.hash = target;
    }
  }, [room?.gameId]); // eslint-disable-line react-hooks/exhaustive-deps

  // face the board towards the side you play
  useEffect(() => {
    if (room?.you) setFlipped(room.you.color === "black");
  }, [room?.gameId, room?.you?.color]); // eslint-disable-line react-hooks/exhaustive-deps

  // ---- engine games are rooms on the server: no client-side AI loop (CLI-04) ----
  useEffect(() => {
    if (mode !== "ai" || page !== "ai" || conn.status !== "open" || conn.session.room || conn.session.seat) return;
    if (startedToken.current === aiStartToken) return;
    startedToken.current = aiStartToken;
    conn.createGame({ name: username.trim() || "Player", mode: "engine", color: humanColor, elo: aiRating });
  }, [mode, page, conn, aiStartToken, humanColor, aiRating, username]);

  function restartAi() {
    if (conn.session.room || conn.session.seat) conn.leave();
    setSelected(null);
    setAiStartToken(n => n + 1);
  }

  function confirmDiscard(): boolean {
    return !gameInProgress || window.confirm("Start over? The current game will be lost.");
  }
  function chooseHumanColor(color: Color) {
    if (color === humanColor) return;
    if (mode === "ai" && !confirmDiscard()) return;
    setHumanColor(color);
    setFlipped(color === "black");
    if (mode === "ai") restartAi();
  }
  function chooseRating(rating: number | null) {
    if (rating === aiRating) return;
    if (mode === "ai" && !confirmDiscard()) return;
    setAiRating(rating);
    if (mode === "ai") restartAi();
  }

  // ---- the position being shown -----------------------------------------
  const placeholder = useMemo(() => new Chess(), []);
  const roomGame = useMemo(() => (activeRoom ? new Chess(activeRoom.fen) : null), [activeRoom?.fen]); // eslint-disable-line react-hooks/exhaustive-deps
  const game: Chess = mode === "local" ? localGame.game : roomGame ?? placeholder;
  const usingRoom = !!roomGame && mode !== "local";
  const fen = game.fen();
  const turn: "w" | "b" = game.turn();

  const sanMoves: string[] = usingRoom ? activeRoom!.moves.map(m => m.san) : game.history();
  const lastUci = usingRoom ? activeRoom!.moves[activeRoom!.moves.length - 1]?.uci : undefined;
  const lastVerbose = usingRoom ? null : game.history({ verbose: true }).slice(-1)[0];
  const lastMove = lastUci ? { from: lastUci.slice(0, 2), to: lastUci.slice(2, 4) } : lastVerbose ? { from: lastVerbose.from, to: lastVerbose.to } : null;

  const resultText: string | null = usingRoom
    ? (activeRoom!.result ? describeResult(activeRoom!.result.result, activeRoom!.result.reason) : null)
    : localGame.result?.kind === "draw" ? "Draw agreed. The game is drawn."
    : localGame.result?.kind === "resigned" ? `${localGame.result.color === "w" ? "White" : "Black"} resigned. ${localGame.result.color === "w" ? "Black" : "White"} wins.`
    : game.isCheckmate() ? `Checkmate. ${turn === "w" ? "Black" : "White"} wins.`
    : game.isStalemate() ? "Stalemate. The game is drawn."
    : game.isDraw() ? "The game is drawn." : null;
  const gameOver = resultText !== null;

  const myColor: Color | null = usingRoom ? activeRoom!.you?.color ?? null : null;
  const mayMove = useCallback((c: "w" | "b") => (usingRoom ? myColor !== null && shortColor(myColor) === c : mode === "local"), [usingRoom, myColor, mode]);
  const canMove = !gameOver && (usingRoom
    ? activeRoom!.state === "active" && myColor !== null && shortColor(myColor) === turn && !activeRoom!.engine?.thinking
    : mode === "local" && page !== "history");

  const statusText = (() => {
    if (resultText) return resultText;
    if (mode !== "local" && !activeRoom) {
      if (conn.status !== "open") return "Connecting to the server…";
      return mode === "online" ? "Create a room or join an opponent" : "Starting the game…";
    }
    if (usingRoom) {
      const r = activeRoom!;
      if (r.state === "waiting") return "Waiting for an opponent";
      if (r.engine?.stalled) return "AI move failed";
      if (r.engine?.thinking) return "Stockfish is thinking…";
      if (game.isCheck()) return `${turn === "w" ? "White" : "Black"} is in check`;
      return r.you && shortColor(r.you.color) === turn ? "Your turn" : mode === "ai" ? "Stockfish is thinking" : "Opponent's turn";
    }
    return game.isCheck() ? `${turn === "w" ? "White" : "Black"} is in check` : `${turn === "w" ? "White" : "Black"} to move`;
  })();

  // ---- selecting and moving ---------------------------------------------
  const legalMoves = useMemo(() => (selected ? game.moves({ square: selected, verbose: true }) : []), [game, selected]);

  const [previewCandidate, setPreviewCandidate] = useState<number | null>(null);
  const [previewPly, setPreviewPly] = useState(0);
  const legalTargets = previewCandidate !== null ? [] : legalMoves.map(m => m.to);

  useEffect(() => {  // a new position invalidates selections and previews
    setSelected(null);
    setPendingPromotion(null);
    setPreviewCandidate(null);
    setPreviewPly(0);
  }, [fen]);

  function commitMove(from: Square, to: Square, promotion?: PromotionPiece) {
    if (usingRoom) conn.move(from, to, promotion);
    else localGame.move(from, to, promotion);
  }

  function onSquare(square: Square) {
    if (!canMove || analyzing || previewCandidate !== null || pendingPromotion) return;
    if (selected && legalTargets.includes(square)) {
      if (legalMoves.some(m => m.to === square && m.promotion)) { setPendingPromotion({ from: selected, to: square }); return; }  // GAME-05
      commitMove(selected, square);
      setSelected(null);
      return;
    }
    const piece = game.get(square);
    setSelected(piece && piece.color === turn && mayMove(piece.color) ? square : null);
  }

  // ---- analysis (over the WebSocket, locked during live online games) ----------
  const [depth, setDepth] = useState(15);
  const [analysis, setAnalysis] = useState<ShownAnalysis & { fen: string } | null>(null);
  const [analyzing, setAnalyzing] = useState(false);
  const [analysisError, setAnalysisError] = useState("");
  const analysisToken = useRef(0);
  const analysisLocked = room?.mode === "online" && room.state === "active";
  const analysisDisabledReason = analysisLocked ? "Analysis is turned off while an online game is in progress."
    : conn.status !== "open" ? "Connect to the server to analyse."
    : gameOver ? "The game is over — there is nothing left to analyse."
    : !analysisEnabled ? "Analysis arrows are switched off in Settings." : null;

  async function analyzePosition() {
    if (analysisDisabledReason) return;
    const token = ++analysisToken.current;
    setAnalyzing(true);
    setAnalysisError("");
    setPreviewCandidate(null);
    try {
      const result = await conn.analyze(fen, depth, 3);
      if (token !== analysisToken.current) return;
      setAnalysis({ result, turn: toTurn(turn), fen });
    } catch (error) {
      if (token !== analysisToken.current) return;
      const message = error instanceof Error ? error.message : "Analysis failed.";
      if (message !== "superseded" && message !== "cancelled") setAnalysisError(message);
    } finally {
      if (token === analysisToken.current) setAnalyzing(false);
    }
  }
  const shown: ShownAnalysis | null = analysis && samePosition(analysis.fen, fen) ? analysis : null;  // CLI-11: never show a stale result
  useEffect(() => { if (analyzing && page !== "analysis") { analysisToken.current++; conn.cancelAnalysis(); setAnalyzing(false); } }, [page]); // eslint-disable-line react-hooks/exhaustive-deps

  const boardGame = useMemo(() => {
    const preview = new Chess(fen);
    const line = previewCandidate === null ? null : shown?.result.lines[previewCandidate];
    if (line) for (const uci of line.pv.slice(0, previewPly)) {
      try { preview.move({ from: uci.slice(0, 2), to: uci.slice(2, 4), promotion: (uci[4] as PromotionPiece | undefined) ?? "q" }); } catch { break; }
    }
    return preview;
  }, [fen, previewCandidate, previewPly, shown]);
  const arrows: BoardArrow[] = page === "analysis" && analysisEnabled && shown && previewCandidate === null
    ? shown.result.lines.flatMap((line, i) => line.pv[0] ? [{ rank: line.rank, from: line.pv[0].slice(0, 2), to: line.pv[0].slice(2, 4), selected: previewCandidate === i }] : [])
    : [];
  const bar = page === "analysis" && evaluationBarEnabled && shown ? evaluationBar(shown.result.score, shown.turn) : null;
  const previewLine = previewCandidate === null ? null : shown?.result.lines[previewCandidate] ?? null;

  // ---- actions ----------------------------------------------------------
  function surrender() {
    if (usingRoom) conn.resign();
    else localGame.resign(turn);
  }
  function offerOrAgreeDraw() {
    if (!usingRoom) { localGame.agreeDraw(); return; }
    const r = activeRoom!;
    if (r.mode === "engine") conn.offerDraw();
    else if (r.drawOffer && r.drawOffer !== r.you?.color) conn.respondDraw(true);
    else if (!r.drawOffer) conn.offerDraw();
  }
  function undoMove() {
    if (usingRoom) conn.takeback();   // engine games only; the server rewinds your move and the reply
    else localGame.undo();            // CLI-01: history is kept, so this works
  }
  function newGame() {
    if (mode === "ai") { if (confirmDiscard()) restartAi(); }
    else if (usingRoom) conn.leave();
    else if (confirmDiscard()) localGame.reset();
  }

  const labels = boardLabels({
    mode, flipped, you: myColor ?? (mode === "ai" ? humanColor : null), players: activeRoom?.players ?? null,
    waitingForOpponent: activeRoom?.state === "waiting"
  });
  const kingSquare = game.isCheck() ? findKing(game, turn) : null;
  const opponent = conn.session.opponent;
  const claimable = !!(activeRoom?.claimable.threefold || activeRoom?.claimable.fiftyMove);
  const drawOfferedToMe = !!activeRoom?.drawOffer && activeRoom.drawOffer !== activeRoom.you?.color;
  const heading = HEADINGS[page];

  const strip = (l: typeof labels.top) => (
    <PlayerStrip
      color={l.color} name={l.name} detail={l.detail}
      active={!gameOver && shortColor(l.color) === turn}
      activeText={usingRoom && myColor === l.color ? "Your move" : activeRoom?.engine?.thinking && l.name === "Stockfish" ? "Thinking" : "To move"}
      clock={usingRoom && activeRoom?.clocks ? <Clock room={activeRoom} color={l.color} /> : undefined}
    />
  );

  const banners: BannerItem[] = [];
  if (conn.status !== "open" && room) banners.push({ id: "conn", tone: "warn", text: "Connection lost. Reconnecting now; your seat is held for a short time." });
  if (opponent === "disconnected" && room?.state === "active") banners.push({ id: "opp", tone: "warn", text: "Your opponent disconnected. They have a minute to come back." });
  if (opponent === "left") banners.push({ id: "left", tone: "info", text: "Your opponent left the game." });
  if (conn.session.engineError) banners.push({ id: "eng", tone: "error", text: engineErrorText(conn.session.engineError.code, conn.session.engineError.message), action: { label: "Retry move", onClick: conn.engineRetry } });
  if (conn.lastError) banners.push({ id: "err", tone: "error", text: `${sentence(conn.lastError.message)}${conn.lastError.retryAfterMs ? ` Try again in ${Math.ceil(conn.lastError.retryAfterMs / 1000)} seconds.` : ""}`, action: { label: "Dismiss", onClick: conn.dismissError } });
  if (conn.session.notice) banners.push({ id: "note", tone: "info", text: sentence(conn.session.notice), action: { label: "Dismiss", onClick: conn.dismissNotice } });

  const actions: ActionItem[] = [];
  const canUndo = usingRoom ? activeRoom!.mode === "engine" : mode === "local";
  if (canUndo) actions.push({ id: "undo", label: usingRoom ? "Take back" : "Undo", short: "Undo", icon: "undo", onClick: undoMove, disabled: sanMoves.length === 0 || gameOver });
  if (page === "analysis") {
    actions.push({ id: "flip", label: "Flip board", short: "Flip", icon: "flip", onClick: () => setFlipped(f => !f) });
  } else {
    if (drawOfferedToMe) {
      actions.push({ id: "accept", label: "Accept draw", short: "Accept", icon: "check", tone: "attention", onClick: () => conn.respondDraw(true) });
      actions.push({ id: "decline", label: "Decline", icon: "x", onClick: () => conn.respondDraw(false) });
    } else {
      actions.push({
        id: "draw", label: activeRoom?.drawOffer ? "Draw offered" : mode === "online" ? "Offer draw" : "Draw", short: activeRoom?.drawOffer ? "Offered" : mode === "online" ? "Draw" : "Draw", icon: "draw", onClick: offerOrAgreeDraw,
        disabled: gameOver || (usingRoom ? activeRoom!.state !== "active" || !!activeRoom!.drawOffer : false)
      });
    }
    if (claimable && !gameOver) actions.push({ id: "claim", label: "Claim draw", short: "Claim", icon: "draw", tone: "attention", onClick: conn.claimDraw });
    actions.push({ id: "resign", label: "Resign", icon: "flag", tone: "danger", onClick: surrender, disabled: gameOver || (usingRoom ? activeRoom!.state !== "active" : mode !== "local") });
    actions.push({ id: "flip", label: "Flip board", short: "Flip", icon: "flip", onClick: () => setFlipped(f => !f) });
    const leaving = usingRoom && mode === "online";
    actions.push({ id: "new", label: leaving ? "Leave game" : "New game", short: leaving ? "Leave" : "New", icon: leaving ? "exit" : "refresh", onClick: newGame });
  }

  const ratingOptions = [...AI_RATING_OPTIONS.map(o => ({ value: o.value as number | "max", label: String(o.value) })), { value: "max" as const, label: "Maximum" }];
  const lobbyOnly = page === "online" && !activeRoom;  // nothing to play yet: show the lobby, not an empty board
  const showBoard = page !== "history" && page !== "settings" && !lobbyOnly;

  const statusSection = (
    <Section title="Game">
      <p className="text-lg font-semibold leading-snug text-ivory" aria-live="polite">{statusText}</p>
      {activeRoom?.drawOffer && !activeRoom.result && <p className="mt-2 text-sm text-signal">{activeRoom.drawOffer === activeRoom.you?.color ? "Draw offer sent. Waiting for your opponent." : "Your opponent offered a draw."}</p>}
      {activeRoom?.mode === "online" && activeRoom.state === "finished" && opponent !== "left" && (
        <div className="mt-4 flex gap-2">
          {activeRoom.rematchOffer && activeRoom.rematchOffer !== activeRoom.you?.color
            ? <><Button variant="primary" className="flex-1" onClick={() => conn.respondRematch(true)}>Accept rematch</Button><Button className="flex-1" onClick={() => conn.respondRematch(false)}>Decline</Button></>
            : <Button variant="primary" className="w-full" disabled={!!activeRoom.rematchOffer} onClick={conn.offerRematch}>{activeRoom.rematchOffer ? "Rematch offered" : "Offer a rematch"}</Button>}
        </div>
      )}
      {sanMoves.length > 0 && <p className="mt-2 text-sm text-mute">Move {Math.floor(sanMoves.length / 2) + 1}</p>}
    </Section>
  );

  return (
    <AppShell page={page} onNavigate={target => goTo(target)} status={conn.status}>
      <header className={showBoard ? "mb-5 hidden lg:block" : "mb-4 lg:mb-6"}>
        <h1 className="font-display text-[1.75rem] leading-tight text-ivory lg:text-4xl">{heading.title}</h1>
        <p className="mt-1 hidden text-sm text-mute sm:block">{heading.subtitle}</p>
      </header>
      <Banners items={banners} />

      {showBoard && (
        <div className="grid gap-4 lg:grid-cols-[minmax(0,1fr)_23rem] lg:items-start xl:gap-8">
          <div className="mx-auto w-full max-w-[min(100%,40rem,calc(100dvh-19rem))] lg:max-w-[min(100%,calc(100dvh-21rem))]">
            <div className="grid gap-2.5">
              {strip(labels.top)}
              <div className="flex gap-3">
                {bar && <EvaluationBar label={bar.label} whitePercent={bar.whitePercent} flipped={flipped} />}
                <div className="min-w-0 flex-1">
                  <Board
                    game={boardGame} flipped={flipped} selected={selected} legalTargets={legalTargets} lastMove={lastMove} checkSquare={kingSquare}
                    onSquareClick={onSquare} arrows={arrows}
                    onArrowClick={i => { setPreviewCandidate(i); setPreviewPly(1); setSelected(null); }}
                    promotion={pendingPromotion ? { color: turn, onPick: p => { commitMove(pendingPromotion.from, pendingPromotion.to, p); setPendingPromotion(null); setSelected(null); }, onCancel: () => setPendingPromotion(null) } : null}
                  />
                </div>
              </div>
              {previewLine && previewCandidate !== null && (
                <div className="flex items-center justify-between gap-3 rounded-xl bg-raised px-4 py-3 ring-1 ring-white/10">
                  <div className="min-w-0"><p className="text-sm font-semibold text-ivory">Line {previewCandidate + 1}</p><p className="truncate text-xs text-mute">{previewLine.pv.join(" ")}</p></div>
                  <div className="flex shrink-0 items-center gap-1">
                    <Button variant="ghost" className="w-10 px-0" onClick={() => setPreviewPly(v => Math.max(0, v - 1))} disabled={previewPly === 0}>←</Button>
                    <span className="w-10 text-center text-xs tabular-nums text-mute">{previewPly}/{previewLine.pv.length}</span>
                    <Button variant="ghost" className="w-10 px-0" onClick={() => setPreviewPly(v => Math.min(previewLine.pv.length, v + 1))} disabled={previewPly >= previewLine.pv.length}>→</Button>
                    <Button variant="ghost" onClick={() => { setPreviewCandidate(null); setPreviewPly(0); }}>Back to game</Button>
                  </div>
                </div>
              )}
              {strip(labels.bottom)}
              <ActionBar actions={actions} />
            </div>
          </div>

          <Panel>
            {page === "analysis" ? (
              <AnalysisPanel
                depth={depth} onDepth={setDepth} analyzing={analyzing} disabledReason={analysisDisabledReason}
                onAnalyze={() => void analyzePosition()} error={analysisError} shown={shown} previewCandidate={previewCandidate}
                onPreview={i => { setPreviewCandidate(i); setPreviewPly(1); setSelected(null); }} arrowsEnabled={analysisEnabled}
              />
            ) : (
              <>
                {statusSection}
                {page === "ai" && (
                  <Section title="Opponent">
                    <div className="grid gap-4">
                      <div><span className="mb-1.5 block text-sm text-mute">Your side</span><Segmented label="Your side" value={humanColor} onChange={chooseHumanColor} options={[{ value: "white", label: "White" }, { value: "black", label: "Black" }]} /></div>
                      <div><span className="mb-1.5 block text-sm text-mute">Bot rating</span><Segmented label="Bot rating" value={aiRating ?? "max"} onChange={v => chooseRating(v === "max" ? null : Number(v))} options={ratingOptions} /></div>
                    </div>
                  </Section>
                )}
                {page === "online" && (
                  <OnlinePanel
                    status={conn.status} room={activeRoom} username={username} onUsernameChange={setUsername}
                    onCreate={o => conn.createGame({ name: username.trim(), mode: "online", color: o.color, timeControl: o.timeControl })}
                    onJoin={code => conn.joinGame(code, username.trim())} onLeave={() => conn.leave()}
                  />
                )}
                <Section title="Moves"><div className="-mx-2 max-h-60 overflow-y-auto"><MoveList moves={sanMoves} /></div></Section>
              </>
            )}
          </Panel>
        </div>
      )}

      {lobbyOnly && (
        <Panel className="mx-auto max-w-xl">
          <OnlinePanel
            status={conn.status} room={null} username={username} onUsernameChange={setUsername}
            onCreate={o => conn.createGame({ name: username.trim(), mode: "online", color: o.color, timeControl: o.timeControl })}
            onJoin={code => conn.joinGame(code, username.trim())} onLeave={() => conn.leave()}
          />
        </Panel>
      )}
      {page === "history" && <Panel className="mx-auto max-w-2xl"><Section title="Moves"><MoveList moves={sanMoves} /></Section></Panel>}
      {page === "settings" && (
        <Panel className="mx-auto max-w-2xl">
          <PlayerSettings
            playerName={username} onPlayerNameChange={setUsername}
            humanColor={humanColor} onHumanColorChange={chooseHumanColor}
            aiRating={aiRating} onAiRatingChange={chooseRating}
            analysisEnabled={analysisEnabled} onAnalysisEnabledChange={setAnalysisEnabled}
            evaluationBarEnabled={evaluationBarEnabled} onEvaluationBarEnabledChange={setEvaluationBarEnabled}
          />
        </Panel>
      )}
    </AppShell>
  );
}

function findKing(game: Chess, color: "w" | "b"): string | null {
  for (const file of "abcdefgh") for (let rank = 1; rank <= 8; rank++) {
    const piece = game.get(`${file}${rank}` as Square);
    if (piece && piece.type === "k" && piece.color === color) return `${file}${rank}`;
  }
  return null;
}
