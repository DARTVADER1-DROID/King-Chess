import { useCallback, useEffect, useState } from "react";
import { Chess } from "chess.js";
import type { AnalysisResponse } from "@king-chess/shared";
import { apiUrl } from "../lib/api.js";

type AiMoveCoordinatorOptions = {
  enabled: boolean;
  fen: string;
  pgn: string;
  elo: number | null;
  generation: number;
  isCurrentGeneration: (generation: number) => boolean;
  onMove: (fen: string, pgn: string) => void;
};

/** Owns Stockfish move requests, cancellation, retry and stale-session protection. */
export function useAiMoveCoordinator({
  enabled, fen, pgn, elo, generation, isCurrentGeneration, onMove
}: AiMoveCoordinatorOptions) {
  const [thinking, setThinking] = useState(false);
  const [error, setError] = useState("");
  const [retryCount, setRetryCount] = useState(0);

  useEffect(() => {
    if (!enabled) {
      setThinking(false);
      return;
    }

    const controller = new AbortController();
    let active = true;
    setThinking(true);
    setError("");

    fetch(apiUrl("/api/analysis"), {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ fen, depth: 22, multiPv: 1, ...(elo === null ? {} : { elo }) }),
      signal: controller.signal
    })
      .then(async response => {
        const data = await response.json() as AnalysisResponse | { error?: string };
        if (!response.ok) throw new Error("error" in data && data.error ? data.error : "Stockfish could not choose a move.");
        const result = data as AnalysisResponse;
        if (!result.bestMove) throw new Error("Stockfish did not return a legal move.");
        if (!active || !isCurrentGeneration(generation)) return;

        const next = new Chess();
        if (pgn) next.loadPgn(pgn);
        else next.load(fen);
        next.move({
          from: result.bestMove.slice(0, 2),
          to: result.bestMove.slice(2, 4),
          promotion: (result.bestMove[4] as "q" | "r" | "b" | "n" | undefined) ?? "q"
        });
        if (active && isCurrentGeneration(generation)) onMove(next.fen(), next.pgn());
      })
      .catch(reason => {
        if (active && reason instanceof Error && reason.name !== "AbortError") setError(reason.message);
      })
      .finally(() => { if (active) setThinking(false); });

    return () => {
      active = false;
      controller.abort();
    };
  }, [enabled, fen, pgn, elo, generation, isCurrentGeneration, onMove, retryCount]);

  const retry = useCallback(() => setRetryCount(count => count + 1), []);
  return { thinking, error, retry };
}
