"""Fast, deterministic contract tests for the King Chess workspace shell."""
from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parents[1]
APP = (ROOT / "apps/web/src/App.tsx").read_text(encoding="utf-8")
CSS = (ROOT / "apps/web/src/style.css").read_text(encoding="utf-8")
ROUTES = (ROOT / "apps/web/src/lib/routes.ts").read_text(encoding="utf-8")
NAVIGATION = (ROOT / "apps/web/src/components/AppNavigation.tsx").read_text(encoding="utf-8")
SHELL = (ROOT / "apps/web/src/components/AppShell.tsx").read_text(encoding="utf-8")
HOOK = (ROOT / "apps/web/src/hooks/useAppNavigation.ts").read_text(encoding="utf-8")
ONLINE = (ROOT / "apps/web/src/components/OnlineWorkspace.tsx").read_text(encoding="utf-8")
MULTIPLAYER_HOOK = (ROOT / "apps/web/src/hooks/useMultiplayerGame.ts").read_text(encoding="utf-8")
AI_RATINGS = (ROOT / "apps/web/src/lib/aiRatings.ts").read_text(encoding="utf-8")


class WorkspaceContractTests(unittest.TestCase):
    def test_all_six_workspaces_are_explicitly_whitelisted(self):
        self.assertRegex(ROUTES, r'APP_PAGES\s*=\s*\[[\s\S]*?"ai"[\s\S]*?"local"[\s\S]*?"online"[\s\S]*?"analysis"[\s\S]*?"history"[\s\S]*?"settings"')

    def test_unknown_hash_falls_back_to_ai_in_pure_route_parser(self):
        self.assertRegex(ROUTES, r'pageFromHash\(hash: string\)[\s\S]*?\?\s*\(value as AppPage\)\s*:\s*"ai"')

    def test_navigation_hook_owns_hash_listener_and_cleans_it_up(self):
        self.assertIn('window.addEventListener("hashchange", syncFromLocation)', HOOK)
        self.assertIn('window.removeEventListener("hashchange", syncFromLocation)', HOOK)

    def test_route_and_game_mode_are_distinct_owners(self):
        self.assertIn("const { page, navigate } = useAppNavigation()", APP)
        self.assertIn("const [mode, setMode] = useState<PlayMode>", APP)
        self.assertIn("function selectWorkspace(nextPage: AppPage)", APP)

    def test_navigation_exposes_current_page_semantics(self):
        self.assertIn('<nav className="app-nav" aria-label="Main navigation">', NAVIGATION)
        self.assertIn('aria-current={page === destination ? "page" : undefined}', NAVIGATION)

    def test_shell_provides_header_and_one_main_landmark(self):
        self.assertIn('<header className="topbar">', SHELL)
        self.assertIn('<main id="main-content" className="app-main"', SHELL)
        self.assertIn('aria-labelledby="workspace-title"', SHELL)

    def test_api_status_is_truthful_and_does_not_claim_engine_readiness(self):
        self.assertIn('"API connected"', SHELL)
        self.assertIn('"API unavailable"', SHELL)
        self.assertNotIn("Engine ready", SHELL)

    def test_game_logic_and_workspace_scoping_remain_in_app_composition(self):
        self.assertIn('{page === "ai" && <section className="mode-options">', APP)
        self.assertIn('{page === "online" && <OnlineWorkspace', APP)
        self.assertIn('<section className="multiplayer-panel" aria-labelledby="multiplayer-title">', ONLINE)
        self.assertNotIn("socket", ONLINE.lower())
        self.assertIn("multiplayer.createGame(username)", APP)
        self.assertIn("multiplayer.joinGame(gameId, username)", APP)
        self.assertIn('{page === "settings" && <PlayerSettings', APP)
        self.assertIn("undoLastTurn(localPgn, fen, mode, aiColor)", APP)
        self.assertIn("session.applyMove({ from: selected, to: square })", APP)
        self.assertIn('multiplayer.submitMove(room.gameId, selected, square)', APP)


    def test_online_workspace_presentation_and_socket_lifecycle_have_separate_owners(self):
        for state in ("connecting", "connected", "reconnecting", "disconnected"):
            self.assertIn(f'{state}:', ONLINE)
        for phase in ("waiting", "active", "finished"):
            self.assertIn(f'room.phase === "{phase}"', ONLINE)
        self.assertIn("pendingAction", ONLINE)
        self.assertIn('socket.on("game:state"', MULTIPLAYER_HOOK)
        self.assertIn('socket.on("game:error"', MULTIPLAYER_HOOK)
        self.assertIn('socket.on("game:ended"', MULTIPLAYER_HOOK)
        self.assertIn('emit("game:move"', MULTIPLAYER_HOOK)
        self.assertNotIn("game:move", ONLINE)
        self.assertIn("setRoom(current => current?.gameId === snapshot.gameId ? snapshot : current)", MULTIPLAYER_HOOK)

    def test_analysis_history_and_board_remain_present(self):
        self.assertIn('{page === "analysis" && <AnalysisWorkspace', APP)
        self.assertIn('{page === "history" && <MoveHistory', APP)
        analysis = (ROOT / "apps/web/src/components/AnalysisWorkspace.tsx").read_text(encoding="utf-8")
        history = (ROOT / "apps/web/src/components/MoveHistory.tsx").read_text(encoding="utf-8")
        preview = (ROOT / "apps/web/src/components/VariationPreview.tsx").read_text(encoding="utf-8")
        self.assertIn("score from the side-to-move perspective", analysis.lower())
        self.assertIn("onCandidateSelect", analysis)
        self.assertIn("role=\"list\"", history)
        self.assertIn("onStepForward", preview)
        self.assertIn("never commits a game move", preview)
        board = (ROOT / "apps/web/src/components/ChessBoard.tsx").read_text(encoding="utf-8")
        self.assertIn('role="group" aria-label="Chess board"', board)


    def test_analysis_history_and_variation_components_have_presentation_only_boundaries(self):
        analysis = (ROOT / "apps/web/src/components/AnalysisWorkspace.tsx").read_text(encoding="utf-8")
        history = (ROOT / "apps/web/src/components/MoveHistory.tsx").read_text(encoding="utf-8")
        preview = (ROOT / "apps/web/src/components/VariationPreview.tsx").read_text(encoding="utf-8")
        for source in (analysis, history, preview):
            self.assertNotIn("fetch(", source)
            self.assertNotIn("new Chess(", source)
            self.assertNotIn("socket", source.lower())
        self.assertIn("score from the side-to-move perspective", analysis.lower())
        self.assertIn("aria-pressed", analysis)
        self.assertIn('role="listitem"', history)
        self.assertIn("onStepBack", preview)
        self.assertIn("onStepForward", preview)
        self.assertIn("onReturn", preview)

    def test_mobile_navigation_remains_scrollable(self):
        self.assertRegex(CSS, r'\.app-nav\s*\{[^}]*overflow-x:\s*auto')
        self.assertRegex(CSS, r'@media\s*\(max-width:\s*700px\)')

    def test_shell_and_route_modules_exist(self):
        for path in ("apps/web/src/lib/routes.ts", "apps/web/src/hooks/useAppNavigation.ts",
                     "apps/web/src/components/AppShell.tsx", "apps/web/src/components/AppNavigation.tsx"):
            self.assertTrue((ROOT / path).is_file(), path)


    def test_ai_controls_and_engine_request_contract_remain_unchanged(self):
        coordinator = (ROOT / "apps/web/src/hooks/useAiMoveCoordinator.ts").read_text(encoding="utf-8")
        self.assertIn('enabled: page === "ai" && mode === "ai"', APP)
        self.assertIn('body: JSON.stringify({ fen, depth: 22, moveTimeMs: getAiMoveTimeMs(elo), multiPv: 1, ...getAiStrengthSettings(elo) })', coordinator)
        self.assertIn('getAiMoveTimeMs', coordinator)
        self.assertIn("AI_RATING_OPTIONS", APP)

    def test_ai_difficulty_maps_to_bounded_time_budgets(self):
        for rating, budget in ((400, 150), (600, 180), (800, 220), (1000, 260), (1200, 300), (1320, 200), (1500, 350), (1700, 500), (1900, 800), (2100, 1200), (2300, 1800), (2500, 2500), (2800, 2500), (3100, 2500)):
            self.assertRegex(AI_RATINGS, rf"\b{rating}\s*:\s*{budget}\b")
        self.assertIn("rating === null ? 2500", AI_RATINGS)
        self.assertIn("export function getAiStrengthSettings", AI_RATINGS)
        for rating, skill in ((400, 0), (600, 3), (800, 6), (1000, 9), (1200, 12)):
            self.assertRegex(AI_RATINGS, rf"\\b{rating}: {skill}\\b")

    def test_analysis_and_evaluation_components_remain_separate(self):
        self.assertIn('import EvaluationBar from "./components/EvaluationBar.js"', APP)
        self.assertIn("{evaluationBarEnabled && (", APP)
        self.assertIn("onEvaluationBarEnabledChange={setEvaluationBarEnabled}", APP)
        self.assertTrue((ROOT / "apps/web/src/components/EvaluationBar.tsx").is_file())

    def test_settings_component_and_rating_preferences_remain_modular(self):
        self.assertIn('import PlayerSettings from "./components/PlayerSettings.js"', APP)
        self.assertIn('{page === "settings" && <PlayerSettings', APP)
        self.assertTrue((ROOT / "apps/web/src/components/PlayerSettings.tsx").is_file())
        self.assertTrue((ROOT / "apps/web/src/lib/aiRatings.ts").is_file())

    def test_navigation_and_board_accessibility_contracts_remain_present(self):
        self.assertIn('aria-label="Main navigation"', NAVIGATION)
        board = (ROOT / "apps/web/src/components/ChessBoard.tsx").read_text(encoding="utf-8")
        self.assertIn('aria-label={`${square}', board)
        self.assertIn('role="group" aria-label="Chess board"', board)

    def test_history_workspace_remains_single_column(self):
        self.assertRegex(CSS, r'\.history-layout\s*\{[^}]*grid-template-columns:\s*minmax\(0,\s*1fr\)')


    def test_game_session_is_the_single_local_position_owner(self):
        self.assertIn('const session = useGameSession()', APP)
        self.assertIn('const fen = multiplayer.room?.fen ?? session.fen', APP)
        self.assertIn('const localPgn = session.pgn', APP)
        self.assertIn('const localResult = session.result', APP)
        self.assertNotIn('useState(START_FEN)', APP)
        self.assertNotIn('setFen(', APP)
        self.assertNotIn('setLocalPgn(', APP)

    def test_online_snapshots_are_not_copied_into_local_session(self):
        self.assertIn('Online snapshots remain server-authoritative; never copy them into local session state.', APP)
        self.assertIn('const fen = multiplayer.room?.fen ?? session.fen', APP)

    def test_ai_stale_responses_are_guarded_by_session_generation(self):
        coordinator = (ROOT / "apps/web/src/hooks/useAiMoveCoordinator.ts").read_text(encoding="utf-8")
        self.assertIn("generation, isCurrentGeneration", coordinator)
        self.assertIn("isCurrentGeneration(generation)", coordinator)
        self.assertIn("controller.abort()", coordinator)
        self.assertIn("isCurrentGeneration(generation) && reason instanceof Error", coordinator)
        self.assertIn("session.resetSession()", APP)

    def test_shared_board_is_presentational_and_semantic(self):
        source = (ROOT / "apps/web/src/components/ChessBoard.tsx").read_text(encoding="utf-8")
        self.assertIn('role="group" aria-label="Chess board"', source)
        self.assertIn('onSquareClick: (square: Square) => void', source)
        self.assertNotIn('new Chess(', source)
        self.assertNotIn('socket', source)
        self.assertIn('<ChessBoard position={boardGame.board()}', APP)

    def test_shared_game_workspace_components_are_extracted(self):
        source = (ROOT / "apps/web/src/components/GameWorkspace.tsx").read_text(encoding="utf-8")
        for name in ("PlayerStrip", "GameActionBar", "GameStatusCard"):
            self.assertIn(f"function {name}", source)
        for name in ("<PlayerStrip", "<GameActionBar", "<GameStatusCard"):
            self.assertIn(name, APP)

    def test_ai_and_local_undo_semantics_are_preserved(self):
        self.assertIn('const humanColor = aiColor === "w" ? "b" : "w"', APP)
        self.assertIn('undoLastTurn(localPgn, fen, mode, aiColor)', APP)
        undo = (ROOT / "apps/web/src/lib/undoGame.ts").read_text(encoding="utf-8")
        self.assertIn('previous.turn() === aiColor', undo)

    def test_session_reducer_has_explicit_exhaustive_transitions(self):
        source = (ROOT / "apps/web/src/lib/gameSession.ts").read_text(encoding="utf-8")
        for action in ("position-committed", "result-set", "session-reset"):
            self.assertIn(action, source)
        self.assertIn("const exhaustive: never = action", source)
        hook = (ROOT / "apps/web/src/hooks/useGameSession.ts").read_text(encoding="utf-8")
        self.assertIn("generationRef.current += 1", hook)


    def test_ai_request_lifecycle_is_isolated_from_app_composition(self):
        coordinator = (ROOT / "apps/web/src/hooks/useAiMoveCoordinator.ts").read_text(encoding="utf-8")
        self.assertIn('fetch(apiUrl("/api/analysis")', coordinator)
        self.assertIn('depth: 22, moveTimeMs: getAiMoveTimeMs(elo), multiPv: 1', coordinator)
        self.assertIn('setRetryCount(count => count + 1)', coordinator)
        self.assertIn('controller.abort()', coordinator)
        self.assertIn("result.bestMove.slice(0, 2) as Square", coordinator)
        self.assertNotIn("new Chess(", coordinator)
        self.assertIn("onMove(intent)", coordinator)
        self.assertIn("onRequestStart()", coordinator)
        self.assertIn("clearAnalysisErrorForAiTurn", APP)
        self.assertNotIn('useMultiplayerGame', coordinator)


    def test_ci_runs_for_all_pull_request_targets_with_read_only_permissions(self):
        workflow = (ROOT / ".github/workflows/ci.yml").read_text(encoding="utf-8")
        self.assertRegex(workflow, r"(?m)^  pull_request:\s*$")
        self.assertRegex(workflow, r"(?m)^permissions:\s*\n  contents: read$")
        self.assertNotRegex(workflow, r"(?m)^  pull_request:\s*\n    branches:")
        self.assertIn("cancel-in-progress: true", workflow)


if __name__ == "__main__":
    unittest.main(verbosity=2)
