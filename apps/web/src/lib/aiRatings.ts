export const AI_RATING_OPTIONS = [
  { value: 1320, label: "1320 · Beginner" },
  { value: 1500, label: "1500 · Casual" },
  { value: 1700, label: "1700 · Club" },
  { value: 1900, label: "1900 · Advanced" },
  { value: 2100, label: "2100 · Expert" },
  { value: 2300, label: "2300 · Master" },
  { value: 2500, label: "2500 · Grandmaster" },
  { value: 2800, label: "2800 · Elite" },
  { value: 3100, label: "3100 · Near maximum" }
] as const;

export type AiRating = (typeof AI_RATING_OPTIONS)[number]["value"] | null;

/** Bounded per-move Stockfish budgets; Elo still controls playing strength. */
const AI_MOVE_TIME_BUDGETS: Record<number, number> = {
  1320: 200,
  1500: 350,
  1700: 500,
  1900: 800,
  2100: 1200,
  2300: 1800,
  2500: 2500,
  2800: 2500,
  3100: 2500
};

export function getAiMoveTimeMs(rating: number | null): number {
  return rating === null ? 2500 : AI_MOVE_TIME_BUDGETS[rating] ?? 350;
}

export function parseStoredAiRating(saved: string | null): AiRating | 1500 {
  if (saved === "max") return null;
  if (saved === null || saved.trim() === "") return 1500;
  const rating = Number(saved);
  return AI_RATING_OPTIONS.some(option => option.value === rating) ? rating as AiRating : 1500;
}

export function readStoredAiRating(): AiRating | 1500 {
  return parseStoredAiRating(localStorage.getItem("king-chess.ai-rating"));
}
