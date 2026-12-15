// A small geometric piece set drawn for this app (45x45 grid). Flat silhouettes read well at any size and on
// both square colours; colours come from the .piece-w / .piece-b rules in index.css.
import type { ReactNode } from "react";

export type PieceKind = "p" | "n" | "b" | "r" | "q" | "k";
const BASE = "M9.5 40h26v-2.6c0-1.6-1.2-2.8-2.8-2.8H12.3c-1.6 0-2.8 1.2-2.8 2.8z";

const SHAPES: Record<PieceKind, ReactNode> = {
  p: <><circle cx="22.5" cy="12.6" r="5.4" /><path d="M18.4 19.3h8.2l1.2 4.4c.5 1.8 1.7 3.5 3.3 5.4l1.3 1.6H12.6l1.3-1.6c1.6-1.9 2.8-3.6 3.3-5.4z" /><path d={BASE} /></>,
  r: <><path d="M12.5 13.5V8.2h4.1v2.6h3.2V8.2h5.4v2.6h3.2V8.2h4.1v5.3l-2.6 3.6 1.8 12.1H13.3l1.8-12.1z" /><path d="M11.2 29.2h22.6l1.2 5.4H10z" /><path d={BASE} /></>,
  b: <><path d="M22.5 4.6c3.2 2.8 7 6.6 7 11.2 0 2.7-1.5 4.6-3.2 5.9l1.9 5.3c.5 1.5 1.3 2.4 3.1 3.8H13.7c1.8-1.4 2.6-2.3 3.1-3.8l1.9-5.3c-1.7-1.3-3.2-3.2-3.2-5.9 0-4.6 3.8-8.4 7-11.2z" /><path className="detail" d="M19.4 12.2l6.2 6.4" /><path className="detail" d="M15.6 27.4h13.8" /><path d={BASE} /></>,
  n: <><path d="M13.5 34.6c.1-5.2 1.9-9.4 5.2-12.4-2.8.1-5.8-.5-7.9-2.3l-1.4-1.2v-3c1.9-3.2 4.9-5.2 6.7-8.4l1-3.6 3.1 2.6c1.2-.4 2.4-.6 3.6-.6 5.7.5 10.4 5.3 11.5 12 .8 5 .5 10.4.4 16.3z" /><circle className="eye" cx="19.2" cy="13.8" r="1.25" /><path className="detail" d="M10.6 17.4l1.9 1.1" /><path d={BASE} /></>,
  q: <><path d="M8.5 13.2l5 14.8h18l5-14.8-6.6 6.7-2.4-9.6-5 8.4-5-8.4-2.4 9.6z" /><circle cx="8" cy="11.8" r="2.4" /><circle cx="15.2" cy="8.2" r="2.4" /><circle cx="22.5" cy="6.6" r="2.4" /><circle cx="29.8" cy="8.2" r="2.4" /><circle cx="37" cy="11.8" r="2.4" /><path d="M12.2 28h20.6l1.6 6.2H10.6z" /><path d={BASE} /></>,
  k: <><path d="M20.6 3.5h3.8v3.1h3.1v3.7h-3.1v3.1h-3.8v-3.1h-3.1V6.6h3.1z" /><path d="M22.5 14c4.8 0 9.6 2.6 9.6 7.4 0 2.6-1.4 4.5-3 6l1.9 3.6H14l1.9-3.6c-1.6-1.5-3-3.4-3-6 0-4.8 4.8-7.4 9.6-7.4z" /><path d="M11.4 30.6h22.2l1.4 4.2H10z" /><path d={BASE} /></>
};

export const PIECE_NAMES: Record<PieceKind, string> = { p: "pawn", n: "knight", b: "bishop", r: "rook", q: "queen", k: "king" };

export default function PieceIcon({ kind, color, className = "piece" }: { kind: PieceKind; color: "w" | "b"; className?: string }) {
  return (
    <svg viewBox="0 0 45 45" className={`${className} ${color === "w" ? "piece-w" : "piece-b"}`} aria-hidden="true">
      {SHAPES[kind]}
    </svg>
  );
}
