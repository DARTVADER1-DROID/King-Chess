import type { Chess, Square } from "chess.js";
import PieceIcon, { PIECE_NAMES, type PieceKind } from "./Pieces.js";

const FILES = ["a", "b", "c", "d", "e", "f", "g", "h"];
export const ARROW_COLORS = ["#7fc8a9", "#f0b35a", "#e5736b"];
export type PromotionPiece = "q" | "r" | "b" | "n";

export interface BoardArrow { rank: number; from: string; to: string; selected: boolean }

interface BoardProps {
  game: Chess;
  flipped: boolean;
  selected: Square | null;
  legalTargets: readonly string[];
  lastMove: { from: string; to: string } | null;
  checkSquare?: string | null;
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

export default function Board({ game, flipped, selected, legalTargets, lastMove, checkSquare, onSquareClick, arrows, onArrowClick, promotion }: BoardProps) {
  const ranks = flipped ? [1, 2, 3, 4, 5, 6, 7, 8] : [8, 7, 6, 5, 4, 3, 2, 1];
  const files = flipped ? [...FILES].reverse() : FILES;
  return (
    <div className="board" role="group" aria-label="Chess board">
      {ranks.map((rank, row) => files.map((file, col) => {
        const square = `${file}${rank}` as Square;
        const piece = game.get(square);
        const dark = (FILES.indexOf(file) + rank) % 2 === 1;
        const target = legalTargets.includes(square);
        return (
          <button
            type="button"
            key={square}
            className="sq"
            data-dark={dark}
            data-selected={selected === square}
            data-last={lastMove?.from === square || lastMove?.to === square}
            data-check={checkSquare === square}
            data-target={target && !piece}
            data-capture={target && !!piece}
            onClick={() => onSquareClick(square)}
            aria-label={`${square}${piece ? `, ${piece.color === "w" ? "white" : "black"} ${PIECE_NAMES[piece.type as PieceKind]}` : ""}`}
          >
            {col === 0 && <span className="coord coord-rank">{rank}</span>}
            {row === 7 && <span className="coord coord-file">{file}</span>}
            {piece && <PieceIcon kind={piece.type as PieceKind} color={piece.color} />}
          </button>
        );
      }))}
      {arrows && arrows.length > 0 && (
        <svg className="pointer-events-none absolute inset-0 size-full" viewBox="0 0 8 8" role="group" aria-label="Engine suggested moves">
          <defs>
            {arrows.map((_, i) => (
              <marker key={i} id={`arrow-${i}`} markerWidth="4" markerHeight="4" refX="3" refY="2" orient="auto" viewBox="0 0 4 4">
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
                strokeWidth={arrow.selected ? 0.17 : 0.12}
                strokeLinecap="round"
                opacity={0.9}
                markerEnd={`url(#arrow-${i})`}
                className="pointer-events-auto cursor-pointer"
                onClick={() => onArrowClick?.(i)}
              />
            );
          })}
        </svg>
      )}
      {promotion && (
        <div className="absolute inset-0 z-10 grid place-items-center bg-night/80 backdrop-blur-[2px]" role="dialog" aria-label="Choose a promotion piece">
          <div className="animate-rise w-[78%] rounded-2xl bg-panel p-4 ring-1 ring-white/12">
            <p className="mb-3 text-center text-sm font-medium text-ivory">Promote the pawn to</p>
            <div className="grid grid-cols-4 gap-2">
              {(["q", "r", "b", "n"] as const).map(p => (
                <button key={p} type="button" aria-label={PIECE_NAMES[p]} onClick={() => promotion.onPick(p)} className="relative aspect-square rounded-xl bg-board-dark transition hover:bg-[#667896] active:scale-95">
                  <PieceIcon kind={p} color={promotion.color} />
                </button>
              ))}
            </div>
            <button type="button" onClick={promotion.onCancel} className="mt-3 h-10 w-full rounded-lg text-sm text-mute hover:bg-white/5 hover:text-ivory">Cancel</button>
          </div>
        </div>
      )}
    </div>
  );
}
