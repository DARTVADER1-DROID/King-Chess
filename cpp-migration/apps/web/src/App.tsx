import { useCallback, useEffect, useMemo, useRef, useState, type ReactNode } from "react";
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
import { AI_RATING_OPTIONS } from "./lib/aiRatings.js";
import { evaluationBar, type Turn } from "./lib/evaluation.js";
import { samePosition } from "./lib/fen.js";
import { describeResult } from "./lib/gameState.js";
import { boardLabels } from "./lib/labels.js";
import { initialMode, isPlayPage, parseHash, planTransition, type Page, type PlayMode } from "./lib/navigation.js";
import { local, readBool } from "./lib/storage.js";

const HEADINGS: Record<Page, { title: ReactNode; subtitle: string }> = {
  ai: { title: <>Play vs <em>Stockfish.</em></>, subtitle: "Challenge Stockfish and sharpen your game." },
  local: { title: <>Local <em>match.</em></>, subtitle: "Two players. One board. Take turns on the same device." },
  online: { title: <>Play <em>online.</em></>, subtitle: "Create a room or join a friend using an invite code." },
  analysis: { title: <>Position <em>analysis.</em></>, subtitle: "Explore engine evaluations, candidate moves and variations in a dedicated analysis workspace." },
  history: { title: <>Move <em>history.</em></>, subtitle: "Review the moves from your current game without the distractions of play controls." },
  settings: { title: <>Player <em>settings.</em></>, subtitle: "Configure your player identity, bot strength and analysis preferences." }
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
    : localGame.result?.kind === "draw" ? "Draw agreed · Game over"
    : localGame.result?.kind === "resigned" ? `${localGame.result.color === "w" ? "White" : "Black"} resigned · ${localGame.result.color === "w" ? "Black" : "White"} wins`
    : game.isCheckmate() ? `Checkmate · ${turn === "w" ? "Black" : "White"} wins`
    : game.isStalemate() ? "Draw · Stalemate"
    : game.isDraw() ? "Draw · Game over" : null;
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
      return r.you && shortColor(r.you.color) === turn ? "Your turn" : mode === "ai" ? "AI is thinking" : "Opponent's turn";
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
  const renderLabel = (l: typeof labels.top, className: string, indicatorClass: string) => (
    <div className={indicatorClass}>
      <div className="player-label"><span className={`avatar ${l.color === "white" ? "white-avatar" : "black-avatar"}`}>{l.color === "white" ? "♔" : "♚"}</span><div><strong>{l.name}</strong><small>{l.detail}</small></div></div>
      <span className={className}>
        {usingRoom && activeRoom && <Clock room={activeRoom} color={l.color} />}
        <span className="turn-indicator">{gameOver ? "" : shortColor(l.color) === turn ? "TO MOVE" : "WAITING"}</span>
      </span>
    </div>
  );

  const apiStatus = conn.status === "open" ? "online" : conn.status === "closed" ? "offline" : "checking";
  const opponent = conn.session.opponent;
  const claimable = activeRoom?.claimable.threefold || activeRoom?.claimable.fiftyMove;
  const heading = HEADINGS[page];
  const navButton = (target: Page, label: string, disabled = false, title?: string) => (
    <button className={page === target ? "nav-link active" : "nav-link"} disabled={disabled} title={title} onClick={() => goTo(target)}>{label}</button>
  );
  const humanSidePicker = (
    <div className="ai-difficulty">
      <span className="mode-option-label">PLAY AS</span>
      <div className="ai-depth-options">
        <button className={humanColor === "white" ? "ai-depth active" : "ai-depth"} onClick={() => chooseHumanColor("white")}>White</button>
        <button className={humanColor === "black" ? "ai-depth active" : "ai-depth"} onClick={() => chooseHumanColor("black")}>Black</button>
      </div>
      <span className="mode-option-label">BOT RATING</span>
      <div className="ai-depth-options">
        {AI_RATING_OPTIONS.map(({ value }) => <button key={value} className={aiRating === value ? "ai-depth active" : "ai-depth"} onClick={() => chooseRating(value)}>{value}</button>)}
        <button className={aiRating === null ? "ai-depth active" : "ai-depth"} onClick={() => chooseRating(null)}>Maximum</button>
      </div>
    </div>
  );

  return (
    <main className="app-shell">
      <header className="topbar">
        <a className="brand" href="#ai" aria-label="King Chess home"><span className="brand-mark">♔</span><span>KING<span className="brand-light">CHESS</span></span></a>
        <nav className="app-nav" aria-label="Main navigation">
          {navButton("ai", "Play vs AI")}
          {navButton("local", "Local")}
          {navButton("online", "Online")}
          {navButton("analysis", "Analysis", false)}
          {navButton("history", "History")}
          {navButton("settings", "Settings")}
        </nav>
        <div className={`api-pill ${apiStatus}`}><i />{conn.status === "open" ? "Server online" : conn.status === "closed" ? "Reconnecting…" : "Connecting"}</div>
      </header>

      <section className="page-heading">
        <div><p className="eyebrow">KING CHESS WORKSPACE</p><h1>{heading.title}</h1><p className="subtitle">{heading.subtitle}</p></div>
        <div className="heading-chip"><span>♟</span> {page.toUpperCase()}</div>
      </section>

      {(conn.session.notice || conn.lastError || (conn.status !== "open" && room) || opponent === "disconnected" || opponent === "left" || conn.session.engineError) && (
        <section className="banners" aria-live="polite">
          {conn.status !== "open" && room && <p className="banner warn">Connection lost — reconnecting. Your seat is held for a short time.</p>}
          {opponent === "disconnected" && room?.state === "active" && <p className="banner warn">Your opponent disconnected. They have a minute to come back.</p>}
          {opponent === "left" && <p className="banner">Your opponent left the game.</p>}
          {conn.session.engineError && <p className="banner error">{conn.session.engineError.message} <button className="quiet-button" onClick={conn.engineRetry}>Retry AI move</button></p>}
          {conn.lastError && <p className="banner error" role="alert">{conn.lastError.message}{conn.lastError.retryAfterMs ? ` Try again in ${Math.ceil(conn.lastError.retryAfterMs / 1000)}s.` : ""} <button className="quiet-button" onClick={conn.dismissError}>Dismiss</button></p>}
          {conn.session.notice && <p className="banner">{conn.session.notice} <button className="quiet-button" onClick={conn.dismissNotice}>Dismiss</button></p>}
        </section>
      )}

      {page === "ai" && <section className="mode-options">{humanSidePicker}</section>}
      {page === "online" && (
        <OnlinePanel
          status={conn.status} room={activeRoom} username={username} onUsernameChange={setUsername}
          onCreate={o => conn.createGame({ name: username.trim(), mode: "online", color: o.color, timeControl: o.timeControl })}
          onJoin={code => conn.joinGame(code, username.trim())} onLeave={() => conn.leave()}
        />
      )}

      {page !== "settings" && (
        <section className={page === "history" ? "game-layout history-layout" : "game-layout"}>
          {page !== "history" && (
            <div className="board-column">
              {renderLabel(labels.top, "label-end", "board-topline")}
              <div className="board-with-eval">
                {bar && <EvaluationBar label={bar.label} whitePercent={bar.whitePercent} />}
                <Board
                  game={boardGame} flipped={flipped} selected={selected} legalTargets={legalTargets} lastMove={lastMove}
                  onSquareClick={onSquare} arrows={arrows}
                  onArrowClick={i => { setPreviewCandidate(i); setPreviewPly(1); setSelected(null); }}
                  promotion={pendingPromotion ? { color: turn, onPick: p => { commitMove(pendingPromotion.from, pendingPromotion.to, p); setPendingPromotion(null); setSelected(null); }, onCancel: () => setPendingPromotion(null) } : null}
                />
              </div>
              {previewLine && previewCandidate !== null && (
                <div className="variation-preview">
                  <div><strong>Previewing line {previewCandidate + 1}</strong><small>{previewLine.pv.join("  ")}</small></div>
                  <div className="variation-controls">
                    <button className="quiet-button" onClick={() => setPreviewPly(v => Math.max(0, v - 1))} disabled={previewPly === 0}>←</button>
                    <span>{previewPly}/{previewLine.pv.length}</span>
                    <button className="quiet-button" onClick={() => setPreviewPly(v => Math.min(previewLine.pv.length, v + 1))} disabled={previewPly >= previewLine.pv.length}>→</button>
                    <button className="quiet-button" onClick={() => { setPreviewCandidate(null); setPreviewPly(0); }}>Return</button>
                  </div>
                </div>
              )}
              {renderLabel(labels.bottom, "label-end", "board-bottomline")}
              <div className="board-actions">
                <button className="quiet-button" onClick={undoMove} disabled={sanMoves.length === 0 || gameOver || (usingRoom ? activeRoom!.mode !== "engine" : mode !== "local")}>↶ <span>Undo</span></button>
                <button className="quiet-button" onClick={offerOrAgreeDraw} disabled={gameOver || (usingRoom ? activeRoom!.state !== "active" || (!!activeRoom!.drawOffer && activeRoom!.drawOffer === activeRoom!.you?.color) : false)}>
                  {activeRoom?.drawOffer && activeRoom.drawOffer !== activeRoom.you?.color ? "Accept draw" : activeRoom?.drawOffer ? "Draw offered" : mode === "online" ? "Offer draw" : "Agree draw"}
                </button>
                {activeRoom?.drawOffer && activeRoom.drawOffer !== activeRoom.you?.color && <button className="quiet-button" onClick={() => conn.respondDraw(false)}>Decline</button>}
                {claimable && !gameOver && <button className="quiet-button" onClick={conn.claimDraw}>Claim draw</button>}
                <button className="quiet-button" onClick={surrender} disabled={gameOver || (usingRoom ? activeRoom!.state !== "active" : mode !== "local")}>⚑ <span>Resign</span></button>
                <button className="quiet-button" onClick={() => setFlipped(f => !f)}>⇅ <span>Flip board</span></button>
                <button className="quiet-button" onClick={newGame}>{usingRoom && mode === "online" ? "↩" : "↻"} <span>{usingRoom && mode === "online" ? "Leave game" : "New game"}</span></button>
              </div>
            </div>
          )}

          <aside className="side-column">
            {page !== "history" && (
              <section className="side-card game-card">
                <div className="card-title-row"><div><p className="eyebrow">CURRENT GAME</p><h2>Game status</h2></div><span className="live-dot" /></div>
                <p className="game-status">{statusText}</p>
                {activeRoom?.drawOffer && !activeRoom.result && <p className="draw-notice">{activeRoom.drawOffer === activeRoom.you?.color ? "Draw offer sent · waiting for opponent" : "Your opponent offered a draw."}</p>}
                {gameOver && <p className="result-note">Game finished.{mode === "online" ? " Offer a rematch or leave the game." : " Start a new game to play again."}</p>}
                {activeRoom?.mode === "online" && activeRoom.state === "finished" && opponent !== "left" && (
                  <div className="rematch-row">
                    {activeRoom.rematchOffer && activeRoom.rematchOffer !== activeRoom.you?.color
                      ? <><button className="lobby-button" onClick={() => conn.respondRematch(true)}>Accept rematch</button><button className="lobby-button secondary" onClick={() => conn.respondRematch(false)}>Decline</button></>
                      : <button className="lobby-button" disabled={!!activeRoom.rematchOffer} onClick={conn.offerRematch}>{activeRoom.rematchOffer ? "Rematch offered" : "Offer rematch"}</button>}
                  </div>
                )}
                <div className="stat-row"><span>Moves played</span><strong>{Math.ceil(sanMoves.length / 2)}</strong></div>
                <div className="stat-row"><span>Full move</span><strong>{Math.floor(sanMoves.length / 2) + 1}</strong></div>
                {activeRoom && <div className="stat-row"><span>Your side</span><strong>{myColor === "white" ? "White" : myColor === "black" ? "Black" : "—"}</strong></div>}
              </section>
            )}
            {page === "history" && <MoveList moves={sanMoves} />}
            {page === "analysis" && (
              <AnalysisPanel
                depth={depth} onDepth={d => { setDepth(d); }} analyzing={analyzing} disabledReason={analysisDisabledReason}
                onAnalyze={() => void analyzePosition()} error={analysisError} shown={shown} previewCandidate={previewCandidate}
                onPreview={i => { setPreviewCandidate(i); setPreviewPly(1); setSelected(null); }} arrowsEnabled={analysisEnabled}
              />
            )}
          </aside>
        </section>
      )}

      {page === "settings" && (
        <PlayerSettings
          playerName={username} onPlayerNameChange={setUsername}
          humanColor={humanColor} onHumanColorChange={chooseHumanColor}
          aiRating={aiRating} onAiRatingChange={chooseRating}
          analysisEnabled={analysisEnabled} onAnalysisEnabledChange={setAnalysisEnabled}
          evaluationBarEnabled={evaluationBarEnabled} onEvaluationBarEnabledChange={setEvaluationBarEnabled}
        />
      )}
      <footer className="app-footer">KING CHESS <span>·</span> Independent play, analysis and review workspaces</footer>
    </main>
  );
}
