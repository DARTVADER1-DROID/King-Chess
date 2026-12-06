// Who is shown at the top and bottom of the board (CLI-02). Derived from the side drawn at each edge,
// so the labels stay correct when the board is flipped or the human plays Black.
import type { Color, PlayerInfo } from "../protocol.generated.js";
import type { PlayMode } from "./navigation.js";

export interface BoardLabel {
  color: Color;
  name: string;
  detail: string;
}

export interface LabelInput {
  mode: PlayMode;
  flipped: boolean;
  you: Color | null;                                   // online and engine rooms
  players: { white: PlayerInfo | null; black: PlayerInfo | null } | null;
  waitingForOpponent: boolean;
}

const COLOR_TITLE: Record<Color, string> = { white: "White", black: "Black" };

function labelFor(color: Color, input: LabelInput): BoardLabel {
  const pieces = `${COLOR_TITLE[color]} pieces`;
  const info = input.players?.[color] ?? null;
  if (input.mode === "local") return { color, name: COLOR_TITLE[color], detail: "Local player" };
  if (input.mode === "ai") {
    const engineSide = info ? info.isEngine : input.you !== null && input.you !== color;
    return engineSide
      ? { color, name: "Stockfish", detail: `AI · ${pieces}` }
      : { color, name: "You", detail: `You · ${pieces}` };
  }
  if (!info) return { color, name: COLOR_TITLE[color], detail: input.waitingForOpponent ? "Waiting for player" : pieces };
  return { color, name: info.name, detail: input.you === color ? `You · ${pieces}` : pieces };
}

export function boardLabels(input: LabelInput): { top: BoardLabel; bottom: BoardLabel } {
  const topColor: Color = input.flipped ? "white" : "black";
  const bottomColor: Color = input.flipped ? "black" : "white";
  return { top: labelFor(topColor, input), bottom: labelFor(bottomColor, input) };
}
