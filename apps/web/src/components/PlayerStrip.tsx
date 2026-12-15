import type { ReactNode } from "react";
import PieceIcon from "./Pieces.js";

interface PlayerStripProps {
  color: "white" | "black";
  name: string;
  detail: string;
  active: boolean;
  clock?: ReactNode;
  activeText?: string;
}

export default function PlayerStrip({ color, name, detail, active, clock, activeText = "To move" }: PlayerStripProps) {
  return (
    <div className={`flex items-center gap-3 rounded-xl px-3 py-2.5 ring-1 transition ${active ? "bg-raised ring-signal/35" : "bg-panel ring-white/8"}`}>
      <span className="grid size-11 shrink-0 place-items-center rounded-lg bg-board-dark/70">
        <PieceIcon kind="k" color={color === "white" ? "w" : "b"} className="piece-static size-8" />
      </span>
      <div className="min-w-0 flex-1">
        <p className="truncate text-[15px] font-semibold leading-tight text-ivory">{name}</p>
        <p className="truncate text-xs text-mute">{detail}</p>
      </div>
      {clock ?? (active && <span className="rounded-full bg-signal/15 px-2.5 py-1 text-xs font-medium text-signal">{activeText}</span>)}
    </div>
  );
}
