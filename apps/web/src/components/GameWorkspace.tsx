type PlayerStripProps = { className: string; color: "white" | "black"; name: string; description: string; toMove: boolean };
export function PlayerStrip({ className, color, name, description, toMove }: PlayerStripProps) {
  return <div className={className}><div className="player-label"><span className={`avatar ${color}-avatar`}>{color === "white" ? "♔" : "♚"}</span><div><strong>{name}</strong><small>{description}</small></div></div><span className="turn-indicator">{toMove ? "TO MOVE" : "WAITING"}</span></div>;
}

type GameActionBarProps = {
  evaluationBarEnabled: boolean; onToggleEvaluationBar: () => void;
  canUndo: boolean; onUndo: () => void; drawLabel: string; canDraw: boolean; onDraw: () => void;
  showDeclineDraw: boolean; onDeclineDraw: () => void; canResign: boolean; onResign: () => void;
  onFlip: () => void; isOnline: boolean; onReset: () => void;
};
export function GameActionBar(props: GameActionBarProps) {
  return <div className="board-actions">
    <button className={props.evaluationBarEnabled ? "quiet-button eval-toggle active" : "quiet-button eval-toggle"} type="button" aria-pressed={props.evaluationBarEnabled} onClick={props.onToggleEvaluationBar}>▥ <span>Eval bar</span></button>
    <button className="quiet-button" onClick={props.onUndo} disabled={!props.canUndo}>↶ <span>Undo</span></button>
    <button className="quiet-button" onClick={props.onDraw} disabled={!props.canDraw}>{props.drawLabel}</button>
    {props.showDeclineDraw && <button className="quiet-button" onClick={props.onDeclineDraw}>Decline</button>}
    <button className="quiet-button" onClick={props.onResign} disabled={!props.canResign}>⚑ <span>Resign</span></button>
    <button className="quiet-button" onClick={props.onFlip}>⇅ <span>Flip board</span></button>
    <button className="quiet-button" onClick={props.onReset}>{props.isOnline ? "↩" : "↻"} <span>{props.isOnline ? "Leave game" : "New game"}</span></button>
  </div>;
}

type GameStatusCardProps = { status: string; movesPlayed: number; fullMove: number; yourSide?: string; drawNotice?: string; resultNotice?: string; aiError?: string; onRetryAi?: () => void };
export function GameStatusCard({ status, movesPlayed, fullMove, yourSide, drawNotice, resultNotice, aiError, onRetryAi }: GameStatusCardProps) {
  return <section className="side-card game-card">
    <div className="card-title-row"><div><p className="eyebrow">CURRENT GAME</p><h2>Game status</h2></div><span className="live-dot" /></div>
    <p className="game-status">{status}</p>
    {drawNotice && <p className="draw-notice">{drawNotice}</p>}
    {resultNotice && <p className="result-note">{resultNotice}</p>}
    {aiError && <div className="analysis-error" role="alert">{aiError} <button className="quiet-button" onClick={onRetryAi}>Retry AI move</button></div>}
    <div className="stat-row"><span>Moves played</span><strong>{movesPlayed}</strong></div>
    <div className="stat-row"><span>Full move</span><strong>{fullMove}</strong></div>
    {yourSide && <div className="stat-row"><span>Your side</span><strong>{yourSide}</strong></div>}
  </section>;
}
