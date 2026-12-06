// All scores are shown from White's point of view (CLI-08); the engine reports them from the side to move.
import type { EngineScore } from "../protocol.generated.js";

export type Turn = "white" | "black";

export interface WhiteScore {
  kind: "cp" | "mate";
  value: number;  // positive: good for White
}

export function toWhite(score: EngineScore, turn: Turn): WhiteScore {
  const sign = turn === "white" ? 1 : -1;
  return { kind: score.kind, value: score.value * sign };
}

export function formatScore(score: EngineScore | null | undefined, turn: Turn): string {
  if (!score) return "—";
  const w = toWhite(score, turn);
  if (w.kind === "mate") return w.value > 0 ? `M${w.value}` : `−M${Math.abs(w.value)}`;
  const pawns = w.value / 100;
  return `${pawns > 0 ? "+" : pawns < 0 ? "−" : ""}${Math.abs(pawns).toFixed(2)}`;
}

export function describeScore(score: EngineScore | null | undefined, turn: Turn): string {
  if (!score) return "Evaluation unavailable";
  const w = toWhite(score, turn);
  if (w.kind === "mate") return w.value > 0 ? `White mates in ${w.value}` : `Black mates in ${Math.abs(w.value)}`;
  return `${formatScore(score, turn)} pawns`;
}

// Logistic mapping (400 points ~ 10:1 odds) so the bar saturates smoothly instead of linearly.
export function whitePercent(score: EngineScore | null | undefined, turn: Turn): number {
  if (!score) return 50;
  const w = toWhite(score, turn);
  if (w.kind === "mate") return w.value > 0 ? 100 : 0;
  return 100 / (1 + Math.pow(10, -w.value / 400));
}

export function evaluationBar(score: EngineScore | null | undefined, turn: Turn): { label: string; whitePercent: number } {
  return { label: formatScore(score, turn), whitePercent: whitePercent(score, turn) };
}
