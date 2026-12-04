import { APP_PAGES, type AppPage } from "../lib/routes.js";
type AppNavigationProps = { page: AppPage; onNavigate: (page: AppPage) => void };
const LABELS: Record<AppPage, string> = {
  ai: "Play vs AI", local: "Local", online: "Online", analysis: "Analysis", history: "History", settings: "Settings"
};
export default function AppNavigation({ page, onNavigate }: AppNavigationProps) {
  return (
    <nav className="app-nav" aria-label="Main navigation">
      {APP_PAGES.map(destination => (
        <button key={destination} type="button"
          className={page === destination ? "nav-link active" : "nav-link"}
          aria-current={page === destination ? "page" : undefined}
          onClick={() => onNavigate(destination)}>
          {LABELS[destination]}
        </button>
      ))}
    </nav>
  );
}
