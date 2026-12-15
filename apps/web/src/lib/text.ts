// Small copy helpers so raw server messages read like sentences in the UI.
export function sentence(message: string): string {
  const text = message.trim();
  if (!text) return text;
  const capped = text[0].toUpperCase() + text.slice(1);
  return /[.!?]$/.test(capped) ? capped : `${capped}.`;
}

export function engineErrorText(code: string, fallback: string): string {
  switch (code) {
    case "ENGINE_UNAVAILABLE": return "Stockfish is not responding right now.";
    case "ENGINE_BUSY": return "Stockfish is busy with other games.";
    case "ENGINE_NO_MOVE":
    case "ENGINE_BAD_MOVE": return "Stockfish returned a move the server could not use.";
    default: return sentence(fallback);
  }
}
