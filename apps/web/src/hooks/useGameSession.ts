import { useCallback, useReducer, useRef } from "react";
import { applySessionMove, gameSessionReducer, INITIAL_GAME_SESSION_STATE, type GameMoveIntent, type LocalGameResult } from "../lib/gameSession.js";

/** Single canonical writer for AI/local position and result. Online snapshots stay server-owned. */
export function useGameSession() {
  const [state, dispatch] = useReducer(gameSessionReducer, INITIAL_GAME_SESSION_STATE);
  const generationRef = useRef(0);
  const commitPosition = useCallback((fen: string, pgn: string) => dispatch({ type: "position-committed", fen, pgn }), []);
  const applyMove = useCallback((intent: GameMoveIntent) => {
    const next = applySessionMove(state, intent);
    dispatch({ type: "position-committed", fen: next.fen, pgn: next.pgn });
  }, [state]);
  const setResult = useCallback((result: LocalGameResult) => dispatch({ type: "result-set", result }), []);
  const resetSession = useCallback(() => {
    generationRef.current += 1;
    dispatch({ type: "session-reset", generation: generationRef.current });
  }, []);
  const isCurrentGeneration = useCallback((generation: number) => generationRef.current === generation, []);
  return { ...state, commitPosition, applyMove, setResult, resetSession, isCurrentGeneration };
}
