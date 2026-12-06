// Pure navigation rules (CLI-03, CLI-09, CLI-10): one function decides what a page change means,
// whether it came from a nav button, the Back button or a pasted URL.
export type Page = "ai" | "local" | "online" | "analysis" | "history" | "settings";
export type PlayMode = "ai" | "local" | "online";

const PAGES: readonly Page[] = ["ai", "local", "online", "analysis", "history", "settings"];

export function isPlayPage(page: Page): page is PlayMode {
  return page === "ai" || page === "local" || page === "online";
}

export function parseHash(hash: string): Page {
  const value = hash.replace(/^#/, "");
  return (PAGES as readonly string[]).includes(value) ? (value as Page) : "ai";
}

// Non-play pages keep the current mode; the default mode is "ai" (not "local").
export function modeForPage(page: Page, current: PlayMode): PlayMode {
  return isPlayPage(page) ? page : current;
}

export function initialMode(hash: string): PlayMode {
  return modeForPage(parseHash(hash), "ai");
}

export interface Transition {
  page: Page;
  mode: PlayMode;
  resetGame: boolean;     // leave the room and clear local state
  needsConfirm: boolean;  // a game is in progress and would be discarded
}

export function planTransition(current: { mode: PlayMode; gameInProgress: boolean }, target: Page): Transition {
  const mode = modeForPage(target, current.mode);
  const resetGame = mode !== current.mode;
  return { page: target, mode, resetGame, needsConfirm: resetGame && current.gameInProgress };
}
