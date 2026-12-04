import { useCallback, useEffect, useState } from "react";
import { pageFromHash, type AppPage } from "../lib/routes.js";

/** Owns the browser hash and visible workspace, never the active game session. */
export function useAppNavigation() {
  const [page, setPage] = useState<AppPage>(() => pageFromHash(window.location.hash));
  useEffect(() => {
    const syncFromLocation = () => setPage(pageFromHash(window.location.hash));
    window.addEventListener("hashchange", syncFromLocation);
    return () => window.removeEventListener("hashchange", syncFromLocation);
  }, []);
  const navigate = useCallback((nextPage: AppPage) => {
    if (window.location.hash !== `#${nextPage}`) window.location.hash = nextPage;
    setPage(nextPage);
  }, []);
  return { page, navigate };
}
