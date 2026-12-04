import type { Square } from "chess.js";
const FILES = ["a", "b", "c", "d", "e", "f", "g", "h"];
const PIECES: Record<string, string> = {
  wk: "♔", wq: "♕", wr: "♖", wb: "♗", wn: "♘", wp: "♙",
  bk: "♚", bq: "♛", br: "♜", bb: "♝", bn: "♞", bp: "♟"
};
const ARROW_COLORS = ["#16a34a", "#d69e2e", "#e07a36"];
export interface BoardPiece { color: "w" | "b"; type: "k" | "q" | "r" | "b" | "n" | "p" }
export interface BoardMoveLine { rank: number; moves: string[] }
type ChessBoardProps = {
  position: (BoardPiece | null)[][];
  flipped: boolean;
  selected: Square | null;
  legalTargets: Square[];
  lastMove?: { from: Square; to: Square };
  showAnalysisArrows: boolean;
  analysisLines: BoardMoveLine[];
  previewCandidate: number | null;
  onSquareClick: (square: Square) => void;
  onPreviewLine: (index: number) => void;
};
function squareCenter(square: string, flipped: boolean) {
  const file = FILES.indexOf(square[0]), rank = Number(square[1]);
  return { x: (flipped ? 7 - file : file) + 0.5, y: (flipped ? rank - 1 : 8 - rank) + 0.5 };
}
/** Pure board renderer; it receives a snapshot and emits interaction intents. */
export default function ChessBoard({ position, flipped, selected, legalTargets, lastMove, showAnalysisArrows, analysisLines, previewCandidate, onSquareClick, onPreviewLine }: ChessBoardProps) {
  const rows = flipped ? [...position].reverse().map(row => [...row].reverse()) : position;
  return <div className="board-frame"><div className="chessboard" role="group" aria-label="Chess board">
    {rows.map((row, rowIndex) => row.map((piece, colIndex) => {
      const rank = flipped ? rowIndex + 1 : 8 - rowIndex;
      const file = FILES[flipped ? 7 - colIndex : colIndex];
      const square = `${file}${rank}` as Square;
      const isLight = (FILES.indexOf(file) + rank) % 2 === 0;
      const isSelected = selected === square, isTarget = legalTargets.includes(square);
      const isLastMove = lastMove?.from === square || lastMove?.to === square;
      return <button type="button" key={square}
        className={`square ${isLight ? "light" : "dark"} ${isSelected ? "selected" : ""} ${isLastMove ? "last-move" : ""} ${isTarget ? "legal-target" : ""}`}
        onClick={() => onSquareClick(square)}
        aria-label={`${square}${piece ? ` ${piece.color === "w" ? "white" : "black"} ${piece.type}` : ""}`}>
        {colIndex === 0 && <span className="coordinate rank-coordinate">{rank}</span>}
        {rowIndex === 7 && <span className="coordinate file-coordinate">{file}</span>}
        {piece && <span className={`piece ${piece.color === "w" ? "white-piece" : "black-piece"}`}>{PIECES[piece.color + piece.type]}</span>}
        {isTarget && !piece && <span className="target-dot" />}
        {isTarget && piece && <span className="capture-ring" />}
      </button>;
    }))}
    {showAnalysisArrows && analysisLines.length > 0 && previewCandidate === null ? <svg className="analysis-arrows" viewBox="0 0 8 8" role="group" aria-label="Engine suggested moves">
      <defs>{analysisLines.map((_, index) => <marker key={index} id={`analysis-arrow-${index}`} markerWidth="4" markerHeight="4" refX="3" refY="2" orient="auto" viewBox="0 0 4 4"><path d="M0 0 L4 2 L0 4 Z" fill={ARROW_COLORS[index % ARROW_COLORS.length]} /></marker>)}</defs>
      {analysisLines.map((line, index) => {
        const move = line.moves[0];
        if (!move || move.length < 4) return null;
        const from = squareCenter(move.slice(0, 2), flipped), to = squareCenter(move.slice(2, 4), flipped);
        return <line key={line.rank} x1={from.x} y1={from.y} x2={to.x} y2={to.y}
          stroke={ARROW_COLORS[index % ARROW_COLORS.length]} strokeWidth={0.11} strokeLinecap="round"
          markerEnd={`url(#analysis-arrow-${index})`} className="analysis-arrow" onClick={() => onPreviewLine(index)} />;
      })}
    </svg> : null}
  </div></div>;
}
