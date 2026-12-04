import type { ReactNode } from "react";
import AppNavigation from "./AppNavigation.js";
import type { AppPage } from "../lib/routes.js";

type ApiStatus = "checking" | "online" | "offline";
type AppShellProps = { page: AppPage; apiStatus: ApiStatus; onNavigate: (page: AppPage) => void; children: ReactNode };

const PAGE_CONTENT: Record<AppPage, { title: string; accent: string; description: string }> = {
  ai: { title: "Play vs", accent: "Stockfish.", description: "Challenge Stockfish and sharpen your game." },
  local: { title: "Local", accent: "match.", description: "Two players. One board. Take turns on the same device." },
  online: { title: "Play", accent: "online.", description: "Create a room or join a friend using an invite code." },
  analysis: { title: "Position", accent: "analysis.", description: "Explore engine evaluations, candidate moves and variations in a dedicated analysis workspace." },
  history: { title: "Move", accent: "history.", description: "Review the moves from your current game without the distractions of play controls." },
  settings: { title: "Player", accent: "settings.", description: "Configure your player identity, bot strength and analysis preferences." }
};

function ApiStatusIndicator({ status }: { status: ApiStatus }) {
  const label = status === "checking" ? "Checking API" : status === "online" ? "API connected" : "API unavailable";
  return <div className={`api-pill ${status}`} role="status" aria-live="polite" aria-atomic="true"><i aria-hidden="true" />{label}</div>;
}

function WorkspaceHeading({ page }: { page: AppPage }) {
  const content = PAGE_CONTENT[page];
  return (
    <section className="page-heading" aria-labelledby="workspace-title">
      <div>
        <p className="eyebrow">KING CHESS WORKSPACE</p>
        <h1 id="workspace-title">{content.title} <em>{content.accent}</em></h1>
        <p className="subtitle">{content.description}</p>
      </div>
      <div className="heading-chip" aria-hidden="true"><span>♟</span> {page.toUpperCase()}</div>
    </section>
  );
}

export default function AppShell({ page, apiStatus, onNavigate, children }: AppShellProps) {
  return (
    <div className="app-shell">
      <header className="topbar">
        <a className="brand" href="#ai" aria-label="King Chess home" onClick={event => { event.preventDefault(); onNavigate("ai"); }}>
          <span className="brand-mark" aria-hidden="true">♔</span>
          <span>KING<span className="brand-light">CHESS</span></span>
        </a>
        <AppNavigation page={page} onNavigate={onNavigate} />
        <ApiStatusIndicator status={apiStatus} />
      </header>
      <main id="main-content" className="app-main" aria-labelledby="workspace-title">
        <WorkspaceHeading page={page} />
        {children}
      </main>
      <footer className="app-footer">KING CHESS <span>·</span> Independent play, analysis and review workspaces</footer>
    </div>
  );
}
