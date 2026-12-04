export const APP_PAGES = ["ai", "local", "online", "analysis", "history", "settings"] as const;
export type AppPage = (typeof APP_PAGES)[number];
export type PlayMode = Extract<AppPage, "ai" | "local" | "online">;
export function pageFromHash(hash: string): AppPage {
  const value = hash.replace(/^#/, "");
  return APP_PAGES.includes(value as AppPage) ? (value as AppPage) : "ai";
}
