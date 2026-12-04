import { useCallback, useEffect, useState } from "react";
import type { AnalysisResponse } from "@king-chess/shared";
import type { Square } from "chess.js";
import { apiUrl } from "../lib/api.js";
import { getAiMoveTimeMs, getAiStrengthSettings } from "../lib/aiRatings.js";

type AiMoveCoordinatorOptions = {
  enabled: boolean;
  fen: string;
  elo: number | null;
  generation: number;
  isCurrentGeneration: (generation: number) => boolean;
  onMove: (intent: { from: Square; to: Square; promotion?: "q" | "r" | "b" | "n" }) => void;
  onRequestStart: () => void;
};

/** Owns Stockfish move requests, cancellation, retry and stale-session protection. */
export function useAiMoveCoordinator({
  enabled, fen, elo, generation, isCurrentGeneration, onMove, onRequestStart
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
    onRequestStart();

    fetch(apiUrl("/api/analysis"), {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ fen, depth: 22, moveTimeMs: getAiMoveTimeMs(elo), multiPv: 1, ...getAiStrengthSettings(elo) }),
      signal: controller.signal
    })
      .then(async response => {
        const data = await response.json() as AnalysisResponse | { error?: string };
        if (!active || !isCurrentGeneration(generation)) return;
        if (!response.ok) throw new Error("error" in data && data.error ? data.error : "Stockfish could not choose a move.");
        const result = data as AnalysisResponse;
        if (!result.bestMove) throw new Error("Stockfish did not return a legal move.");

        if (!/^[a-h][1-8][a-h][1-8][qrbn]?$/.test(result.bestMove)) {
          throw new Error("Stockfish returned an invalid move.");
        }
        const intent = {
          from: result.bestMove.slice(0, 2) as Square,
          to: result.bestMove.slice(2, 4) as Square,
          ...(result.bestMove[4] ? { promotion: result.bestMove[4] as "q" | "r" | "b" | "n" } : {})
        };
        if (active && isCurrentGeneration(generation)) onMove(intent);
      })
      .catch(reason => {
        if (active && isCurrentGeneration(generation) && reason instanceof Error && reason.name !== "AbortError") setError(reason.message);
      })
      .finally(() => { if (active) setThinking(false); });

    return () => {
      active = false;
      controller.abort();
    };
  }, [enabled, fen, elo, generation, isCurrentGeneration, onMove, onRequestStart, retryCount]);

  const retry = useCallback(() => setRetryCount(count => count + 1), []);
  return { thinking, error, retry };
}
