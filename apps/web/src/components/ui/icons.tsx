import type { ReactNode } from "react";

export type IconName =
  | "bot" | "users" | "globe" | "chart" | "list" | "sliders" | "undo" | "flag" | "draw" | "flip" | "plus" | "exit" | "check" | "x" | "refresh" | "wifi";

const PATHS: Record<IconName, ReactNode> = {
  bot: <><rect x="4" y="8" width="16" height="11" rx="3" /><path d="M12 8V5" /><circle cx="12" cy="4" r="1" /><path d="M9 13h.01M15 13h.01M9.5 16.2h5" /></>,
  users: <><circle cx="9" cy="8" r="3" /><path d="M3.5 19.5c0-3 2.4-5.5 5.5-5.5s5.5 2.5 5.5 5.5" /><circle cx="17" cy="9" r="2.4" /><path d="M16.5 14c2.5 0 4.5 1.9 4.5 4.5" /></>,
  globe: <><circle cx="12" cy="12" r="9" /><path d="M3 12h18M12 3c2.5 2.6 3.8 5.6 3.8 9S14.5 18.4 12 21c-2.5-2.6-3.8-5.6-3.8-9S9.5 5.6 12 3z" /></>,
  chart: <path d="M5 20V11M12 20V4M19 20v-6" />,
  list: <><path d="M9 6h11M9 12h11M9 18h11" /><path d="M4.5 6h.01M4.5 12h.01M4.5 18h.01" /></>,
  sliders: <><path d="M4 7h9M17 7h3M4 17h3M11 17h9" /><circle cx="15" cy="7" r="2" /><circle cx="9" cy="17" r="2" /></>,
  undo: <><path d="M9 6 4 11l5 5" /><path d="M4 11h9a6 6 0 0 1 6 6v1" /></>,
  flag: <><path d="M5 21V4" /><path d="M5 5h12l-2 4 2 4H5" /></>,
  draw: <path d="M6 9h12M6 15h12" />,
  flip: <path d="M7 4v13l-3-3M17 20V7l3 3" />,
  plus: <path d="M12 5v14M5 12h14" />,
  exit: <path d="M10 4H5v16h5M15 8l4 4-4 4M19 12H9" />,
  check: <path d="M5 12.5 9.5 17 19 7" />,
  x: <path d="M6 6l12 12M18 6 6 18" />,
  refresh: <path d="M20 12a8 8 0 1 1-2.3-5.7M20 4v5h-5" />,
  wifi: <><path d="M3 9a14 14 0 0 1 18 0M6 12.5a9.5 9.5 0 0 1 12 0M9 16a5 5 0 0 1 6 0" /><path d="M12 19.5h.01" /></>
};

export function Icon({ name, className = "size-5" }: { name: IconName; className?: string }) {
  return (
    <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="1.75" strokeLinecap="round" strokeLinejoin="round" className={className} aria-hidden="true">
      {PATHS[name]}
    </svg>
  );
}
