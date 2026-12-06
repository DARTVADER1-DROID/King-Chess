import type { Chess, Square } from "chess.js";

const FILES = ["a", "b", "c", "d", "e", "f", "g", "h"];
const PIECES: Record<string, string> = {
  wk: "♔", wq: "♕", wr: "♖", wb: "♗", wn: "♘", wp: "♙",
  bk: "♚", bq: "♛", br: "♜", bb: "♝", bn: "♞", bp: "♟"
};
export const ARROW_COLORS = ["#16a34a", "#d69e2e", "#e07a36"];
export type PromotionPiece = "q" | "r" | "b" | "n";

export interface BoardArrow { rank: number; from: string; to: string; selected: boolean }

interface BoardProps {
  game: Chess;
  flipped: boolean;
  selected: Square | null;
  legalTargets: readonly string[];
  lastMove: { from: string; to: string } | null;
  onSquareClick(square: Square): void;
  arrows?: readonly BoardArrow[];
  onArrowClick?(index: number): void;
  promotion?: { color: "w" | "b"; onPick(piece: PromotionPiece): void; onCancel(): void } | null;
}

function squareCenter(square: string, flipped: boolean) {
  const file = FILES.indexOf(square[0]);
  const rank = Number(square[1]);
  return { x: (flipped ? 7 - file : file) + 0.5, y: (flipped ? rank - 1 : 8 - rank) + 0.5 };
}

export default function Board({ game, flipped, selected, legalTargets, lastMove, onSquareClick, arrows, onArrowClick, promotion }: BoardProps) {
  const ranks = flipped ? [1, 2, 3, 4, 5, 6, 7, 8] : [8, 7, 6, 5, 4, 3, 2, 1];
  const files = flipped ? [...FILES].reverse() : FILES;
  return (
    <div className="board-frame">
      <div className="chessboard" role="group" aria-label="Chess board">
        {ranks.map((rank, row) => files.map((file, col) => {
          const square = `${file}${rank}` as Square;
          const piece = game.get(square);
          const light = (FILES.indexOf(file) + rank) % 2 === 0;
          const target = legalTargets.includes(square);
          const last = lastMove?.from === square || lastMove?.to === square;
          return (
            <button
              type="button"
              key={square}
              className={`square ${light ? "light" : "dark"} ${selected === square ? "selected" : ""} ${last ? "last-move" : ""} ${target ? "legal-target" : ""}`}
              onClick={() => onSquareClick(square)}
              aria-label={`${square}${piece ? ` ${piece.color === "w" ? "white" : "black"} ${piece.type}` : ""}`}
            >
              {col === 0 && <span className="coordinate rank-coordinate">{rank}</span>}
              {row === 7 && <span className="coordinate file-coordinate">{file}</span>}
              {piece && <span className={`piece ${piece.color === "w" ? "white-piece" : "black-piece"}`}>{PIECES[piece.color + piece.type]}</span>}
              {target && !piece && <span className="target-dot" />}
              {target && piece && <span className="capture-ring" />}
            </button>
          );
        }))}
        {arrows && arrows.length > 0 && (
          <svg className="analysis-arrows" viewBox="0 0 8 8" role="group" aria-label="Engine suggested moves">
            <defs>
              {arrows.map((_, i) => (
                <marker key={i} id={`analysis-arrow-${i}`} markerWidth="4" markerHeight="4" refX="3" refY="2" orient="auto" viewBox="0 0 4 4">
                  <path d="M0 0 L4 2 L0 4 Z" fill={ARROW_COLORS[i % ARROW_COLORS.length]} />
                </marker>
              ))}
            </defs>
            {arrows.map((arrow, i) => {
              const from = squareCenter(arrow.from, flipped);
              const to = squareCenter(arrow.to, flipped);
              return (
                <line
                  key={arrow.rank}
                  x1={from.x} y1={from.y} x2={to.x} y2={to.y}
                  stroke={ARROW_COLORS[i % ARROW_COLORS.length]}
                  strokeWidth={arrow.selected ? 0.15 : 0.11}
                  strokeLinecap="round"
                  markerEnd={`url(#analysis-arrow-${i})`}
                  className={arrow.selected ? "analysis-arrow selected" : "analysis-arrow"}
                  onClick={() => onArrowClick?.(i)}
                />
              );
            })}
          </svg>
        )}
        {promotion && (
          <div className="promotion-picker" role="dialog" aria-label="Choose a promotion piece">
            <p>Promote to</p>
            <div>
              {(["q", "r", "b", "n"] as const).map(p => (
                <button key={p} type="button" aria-label={{ q: "Queen", r: "Rook", b: "Bishop", n: "Knight" }[p]} onClick={() => promotion.onPick(p)}>
                  {PIECES[promotion.color + p]}
                </button>
              ))}
            </div>
            <button type="button" className="quiet-button" onClick={promotion.onCancel}>Cancel</button>
          </div>
        )}
      </div>
    </div>
  );
}
