import { Chess, type Square } from "chess.js";

export type LocalGameResult = "draw" | "white-resigned" | "black-resigned" | null;
export interface GameSessionState {
  readonly fen: string;
  readonly pgn: string;
  readonly result: LocalGameResult;
  readonly generation: number;
}
export type GameMoveIntent = { from: Square; to: Square; promotion?: "q" | "r" | "b" | "n" };
export type GameSessionAction =
  | { type: "position-committed"; fen: string; pgn: string }
  | { type: "result-set"; result: LocalGameResult }
  | { type: "session-reset"; generation: number };

const INITIAL_FEN = new Chess().fen();
export const INITIAL_GAME_SESSION_STATE: GameSessionState = { fen: INITIAL_FEN, pgn: "", result: null, generation: 0 };


/** Apply a legal move to a detached copy; never mutate the canonical state object. */
export function applySessionMove(state: GameSessionState, intent: GameMoveIntent): Pick<GameSessionState, "fen" | "pgn"> {
  const game = new Chess();
  if (state.pgn) game.loadPgn(state.pgn);
  else game.load(state.fen);
  game.move({ from: intent.from, to: intent.to, ...(intent.promotion ? { promotion: intent.promotion } : {}) });
  return { fen: game.fen(), pgn: game.history().length === 0 ? "" : game.pgn() };
}

export function gameSessionReducer(state: GameSessionState, action: GameSessionAction): GameSessionState {
  switch (action.type) {
    case "position-committed": return { ...state, fen: action.fen, pgn: action.pgn };
    case "result-set": return { ...state, result: action.result };
    case "session-reset": return { fen: INITIAL_FEN, pgn: "", result: null, generation: action.generation };
    default: {
      const exhaustive: never = action;
      return exhaustive;
    }
  }
}
