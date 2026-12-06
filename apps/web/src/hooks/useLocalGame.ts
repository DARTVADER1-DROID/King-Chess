// Pass-and-play on one device. The move list lives in PGN so undo always has history (CLI-01),
// and the game survives a reload (CLI-10).
import { useCallback, useEffect, useMemo, useState } from "react";
import { Chess, type Square } from "chess.js";
import { local as store } from "../lib/storage.js";

const KEY = "king-chess.local-game";

export type LocalResult = { kind: "draw" } | { kind: "resigned"; color: "w" | "b" };

function load(): { pgn: string; result: LocalResult | null } {
  const raw = store.get(KEY);
  if (!raw) return { pgn: "", result: null };
  try {
    const v = JSON.parse(raw) as { pgn?: unknown; result?: LocalResult | null };
    const pgn = typeof v.pgn === "string" ? v.pgn : "";
    if (pgn) new Chess().loadPgn(pgn);  // throws on a corrupt saved game
    return { pgn, result: v.result ?? null };
  } catch {
    return { pgn: "", result: null };
  }
}

function replay(pgn: string): Chess {
  const g = new Chess();
  if (pgn) {
    try { g.loadPgn(pgn); } catch { return new Chess(); }
  }
  return g;
}

export interface LocalGame {
  game: Chess;
  result: LocalResult | null;
  inProgress: boolean;
  move(from: Square, to: Square, promotion?: "q" | "r" | "b" | "n"): boolean;
  undo(): void;
  reset(): void;
  resign(color: "w" | "b"): void;
  agreeDraw(): void;
}

export function useLocalGame(): LocalGame {
  const [initial] = useState(load);
  const [pgn, setPgn] = useState(initial.pgn);
  const [result, setResult] = useState<LocalResult | null>(initial.result);
  const game = useMemo(() => replay(pgn), [pgn]);

  useEffect(() => { store.set(KEY, JSON.stringify({ pgn, result })); }, [pgn, result]);

  const move = useCallback((from: Square, to: Square, promotion?: "q" | "r" | "b" | "n") => {
    if (result) return false;
    const next = replay(pgn);
    try {
      next.move({ from, to, ...(promotion ? { promotion } : {}) });
    } catch {
      return false;
    }
    setPgn(next.pgn());
    return true;
  }, [pgn, result]);

  const undo = useCallback(() => {
    if (result) return;
    const next = replay(pgn);
    if (next.undo()) setPgn(next.pgn());
  }, [pgn, result]);

  return {
    game, result, move, undo,
    inProgress: pgn !== "" && !result && !game.isGameOver(),
    reset: () => { setPgn(""); setResult(null); },
    resign: color => { if (!result && !game.isGameOver()) setResult({ kind: "resigned", color }); },
    agreeDraw: () => { if (!result && !game.isGameOver()) setResult({ kind: "draw" }); }
  };
}
