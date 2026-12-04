import { useCallback, useReducer, useRef } from "react";
import { Chess } from "chess.js";

export type LocalGameResult = "draw" | "white-resigned" | "black-resigned" | null;
export interface GameSessionState {
  readonly fen: string;
  readonly pgn: string;
  readonly result: LocalGameResult;
  readonly generation: number;
}
type GameSessionAction =
  | { type: "position-committed"; fen: string; pgn: string }
  | { type: "result-set"; result: LocalGameResult }
  | { type: "session-reset"; generation: number };
const INITIAL_FEN = new Chess().fen();
const INITIAL_STATE: GameSessionState = { fen: INITIAL_FEN, pgn: "", result: null, generation: 0 };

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

/** Single canonical writer for AI/local position and result. Online snapshots stay server-owned. */
export function useGameSession() {
  const [state, dispatch] = useReducer(gameSessionReducer, INITIAL_STATE);
  const generationRef = useRef(0);
  const commitPosition = useCallback((fen: string, pgn: string) => dispatch({ type: "position-committed", fen, pgn }), []);
  const setResult = useCallback((result: LocalGameResult) => dispatch({ type: "result-set", result }), []);
  const resetSession = useCallback(() => {
    generationRef.current += 1;
    dispatch({ type: "session-reset", generation: generationRef.current });
  }, []);
  const isCurrentGeneration = useCallback((generation: number) => generationRef.current === generation, []);
  return { ...state, commitPosition, setResult, resetSession, isCurrentGeneration };
}
