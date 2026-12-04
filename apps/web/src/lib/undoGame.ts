import { Chess } from "chess.js";

export type GameMode = "ai" | "local" | "online";

export interface UndoPosition {
  fen: string;
  pgn: string;
}

/**
 * Undo one move in local games, or one complete human/engine turn in AI games.
 * The second undo is keyed to the configured engine color, not a fixed color.
 */
export function undoLastTurn(pgn: string, fen: string, mode: GameMode, aiColor: "w" | "b"): UndoPosition | null {
  const previous = new Chess();
  if (pgn) previous.loadPgn(pgn);
  else previous.load(fen);

  if (!previous.undo()) return null;
  if (mode === "ai" && previous.turn() === aiColor) previous.undo();

  return { fen: previous.fen(), pgn: previous.history().length === 0 ? "" : previous.pgn() };
}
