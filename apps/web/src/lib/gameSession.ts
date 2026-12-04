import { Chess } from "chess.js";

export type LocalGameResult = "draw" | "white-resigned" | "black-resigned" | null;
export interface GameSessionState {
  readonly fen: string;
  readonly pgn: string;
  readonly result: LocalGameResult;
  readonly generation: number;
}
export type GameSessionAction =
  | { type: "position-committed"; fen: string; pgn: string }
  | { type: "result-set"; result: LocalGameResult }
  | { type: "session-reset"; generation: number };

const INITIAL_FEN = new Chess().fen();
export const INITIAL_GAME_SESSION_STATE: GameSessionState = { fen: INITIAL_FEN, pgn: "", result: null, generation: 0 };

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
