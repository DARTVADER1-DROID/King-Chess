import type { ReactNode } from "react";
import type { Page } from "../lib/navigation.js";
import type { ConnectionStatus } from "../hooks/useGameConnection.js";
import PieceIcon from "./Pieces.js";
import { Icon, type IconName } from "./ui/icons.js";

const NAV: ReadonlyArray<{ id: Page; label: string; icon: IconName }> = [
  { id: "ai", label: "Computer", icon: "bot" },
  { id: "local", label: "Local", icon: "users" },
  { id: "online", label: "Online", icon: "globe" },
  { id: "analysis", label: "Analysis", icon: "chart" },
  { id: "history", label: "Moves", icon: "list" },
  { id: "settings", label: "Settings", icon: "sliders" }
];

const STATUS: Record<ConnectionStatus, { text: string; dot: string }> = {
  open: { text: "Connected", dot: "bg-ok" },
  connecting: { text: "Connecting", dot: "bg-mute" },
  closed: { text: "Reconnecting", dot: "bg-signal animate-pulse" }
};

function Brand() {
  return (
    <a href="#ai" className="flex items-center gap-3" aria-label="King Chess home">
      <span className="grid size-9 place-items-center rounded-lg bg-signal"><PieceIcon kind="k" color="b" className="piece-static size-7" /></span>
      <span className="font-display text-2xl leading-none text-ivory">King Chess</span>
    </a>
  );
}

function ConnectionDot({ status }: { status: ConnectionStatus }) {
  const s = STATUS[status];
  return <span className="inline-flex items-center gap-2 text-xs text-mute" role="status"><i className={`size-2 rounded-full ${s.dot}`} />{s.text}</span>;
}

interface AppShellProps {
  page: Page;
  onNavigate(page: Page): void;
  status: ConnectionStatus;
  children: ReactNode;
}

export default function AppShell({ page, onNavigate, status, children }: AppShellProps) {
  return (
    <div className="min-h-dvh lg:grid lg:grid-cols-[15.5rem_minmax(0,1fr)]">
      {/* desktop rail */}
      <aside className="sticky top-0 hidden h-dvh flex-col justify-between border-r border-white/8 bg-night px-4 py-6 lg:flex">
        <div>
          <div className="px-2"><Brand /></div>
          <nav className="mt-9 grid gap-1" aria-label="Main navigation">
            {NAV.map(item => (
              <button
                key={item.id}
                type="button"
                onClick={() => onNavigate(item.id)}
                aria-current={page === item.id ? "page" : undefined}
                className={`flex h-11 items-center gap-3 rounded-lg px-3 text-sm font-medium transition ${page === item.id ? "bg-raised text-ivory ring-1 ring-white/10" : "text-mute hover:bg-white/5 hover:text-ivory"}`}
              >
                <Icon name={item.icon} className={`size-5 ${page === item.id ? "text-signal" : ""}`} />
                {item.label}
              </button>
            ))}
          </nav>
        </div>
        <div className="px-2"><ConnectionDot status={status} /></div>
      </aside>

      <div className="min-w-0">
        {/* mobile top bar */}
        <header className="sticky top-0 z-20 flex h-14 items-center justify-between border-b border-white/8 bg-night/90 px-4 backdrop-blur lg:hidden">
          <Brand />
          <ConnectionDot status={status} />
        </header>
        <main className="mx-auto w-full max-w-[1280px] px-3 pb-28 pt-4 sm:px-6 lg:px-10 lg:pb-12 lg:pt-8">{children}</main>
      </div>

      {/* mobile tab bar */}
      <nav className="fixed inset-x-0 bottom-0 z-30 border-t border-white/10 bg-night/95 pb-[env(safe-area-inset-bottom)] backdrop-blur lg:hidden" aria-label="Main navigation">
        <div className="mx-auto grid max-w-xl grid-cols-6">
          {NAV.map(item => (
            <button
              key={item.id}
              type="button"
              onClick={() => onNavigate(item.id)}
              aria-current={page === item.id ? "page" : undefined}
              className={`relative flex h-14 flex-col items-center justify-center gap-0.5 text-[11px] font-medium transition ${page === item.id ? "text-signal" : "text-mute"}`}
            >
              {page === item.id && <span className="absolute top-0 h-0.5 w-7 rounded-full bg-signal" />}
              <Icon name={item.icon} className="size-5" />
              {item.label}
            </button>
          ))}
        </div>
      </nav>
    </div>
  );
}
