"""Browser-level worst-case tests for the King Chess feature workspaces.

Run from the repository root after installing requirements-test.txt and Chromium:
    python -m unittest discover -s tests -p 'test_*.py' -v
"""
from pathlib import Path
import os
import subprocess
import time
import unittest

from playwright.sync_api import sync_playwright

ROOT = Path(__file__).resolve().parents[1]
BASE_URL = os.environ.get("KING_CHESS_TEST_URL", "http://127.0.0.1:4173")


class WorkspaceFunctionalTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.server = subprocess.Popen(
            ["pnpm", "--filter", "@king-chess/web", "exec", "vite", "--host", "127.0.0.1", "--port", "4173", "--strictPort"],
            cwd=ROOT, stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT,
        )
        cls.playwright = sync_playwright().start()
        cls.browser = cls.playwright.chromium.launch(headless=True)
        # Wait for Vite to become reachable; fail loudly rather than silently skipping.
        deadline = time.time() + 45
        last_error = None
        while time.time() < deadline:
            try:
                page = cls.browser.new_page()
                page.goto(BASE_URL, wait_until="domcontentloaded", timeout=3000)
                page.close()
                break
            except Exception as exc:
                last_error = exc
                if cls.server.poll() is not None:
                    last_error = f"Vite process exited with code {cls.server.returncode}; last browser error: {exc}"
                    break
                time.sleep(0.5)
        else:
            cls.browser.close()
            cls.playwright.stop()
            cls.server.terminate()
            raise RuntimeError(f"Vite did not start at {BASE_URL}: {last_error}")

    @classmethod
    def tearDownClass(cls):
        cls.browser.close()
        cls.playwright.stop()
        cls.server.terminate()
        try:
            cls.server.wait(timeout=10)
        except subprocess.TimeoutExpired:
            cls.server.kill()

    def setUp(self):
        self.context = self.browser.new_context(viewport={"width": 1365, "height": 900})
        self.page = self.context.new_page()
        self.page.route("**/api/health", lambda route: route.fulfill(status=200, content_type="application/json", body='{"status":"ok"}'))
        self.page.route("**/api/analysis", lambda route: route.fulfill(status=503, content_type="application/json", body='{"error":"Engine unavailable in UI isolation test"}'))
        self.page.goto(BASE_URL, wait_until="networkidle")
        self.page.get_by_role("navigation", name="Main navigation").wait_for()

    def tearDown(self):
        self.context.close()

    def heading(self):
        return self.page.locator(".page-heading h1").inner_text()

    def test_visual_baseline_across_workspaces_and_reference_viewports(self):
        """Capture workspace screenshots and guard responsive geometry."""
        screenshot_dir = ROOT / "test-results" / "visual-baseline"
        screenshot_dir.mkdir(parents=True, exist_ok=True)

        routes = ("ai", "local", "online", "analysis", "history", "settings")
        viewports = (
            (320, 740),
            (375, 812),
            (768, 1024),
            (1440, 1000),
        )
        board_routes = {"ai", "local", "online", "analysis"}

        # Guard the small-text and board-coordinate palette against low contrast.
        self.page.goto(f"{BASE_URL}/#local", wait_until="networkidle")
        contrast = self.page.evaluate("""() => {
            const style = getComputedStyle(document.documentElement);
            const color = (name) => {
                const value = style.getPropertyValue(name).trim();
                const hex = value.replace("#", "");
                return [0, 2, 4].map((offset) => parseInt(hex.slice(offset, offset + 2), 16) / 255);
            };
            const luminance = (rgb) => rgb
                .map((channel) => channel <= 0.04045 ? channel / 12.92 : ((channel + 0.055) / 1.055) ** 2.4)
                .reduce((sum, channel, index) => sum + channel * [0.2126, 0.7152, 0.0722][index], 0);
            const ratio = (foreground, background) => {
                const values = [luminance(color(foreground)), luminance(color(background))].sort((a, b) => b - a);
                return (values[0] + 0.05) / (values[1] + 0.05);
            };
            return {
                mutedOnCanvas: ratio("--color-text-muted", "--color-canvas"),
                focusOnSurface: ratio("--color-focus", "--color-surface-raised"),
                coordinateOnLight: ratio("--color-coordinate-light", "--color-board-light"),
                coordinateOnLastLight: ratio("--color-coordinate-light", "--color-board-last-move-light"),
                coordinateOnDark: ratio("--color-coordinate-dark", "--color-board-dark"),
                coordinateOnLastDark: ratio("--color-coordinate-on-highlight", "--color-board-last-move-dark"),
                coordinateOnSelected: ratio("--color-coordinate-on-highlight", "--color-board-selected"),
            };
        }""")
        self.assertGreaterEqual(contrast["mutedOnCanvas"], 4.5, contrast)
        self.assertGreaterEqual(contrast["focusOnSurface"], 3.0, contrast)
        for key in (
            "coordinateOnLight",
            "coordinateOnLastLight",
            "coordinateOnDark",
            "coordinateOnLastDark",
            "coordinateOnSelected",
        ):
            self.assertGreaterEqual(contrast[key], 4.5, contrast)

        for width, height in viewports:
            self.page.set_viewport_size({"width": width, "height": height})
            for route in routes:
                with self.subTest(route=route, viewport=width):
                    self.page.goto(f"{BASE_URL}/#{route}", wait_until="networkidle")
                    self.assertTrue(self.page.locator(".app-nav").is_visible())
                    self.assertLessEqual(
                        self.page.evaluate("document.documentElement.scrollWidth"),
                        self.page.evaluate("document.documentElement.clientWidth") + 1,
                        f"Unexpected document overflow at {width}px in {route}",
                    )

                    if route in board_routes:
                        board = self.page.locator(".chessboard").bounding_box()
                        self.assertIsNotNone(board, f"Board missing at {width}px in {route}")
                        self.assertLessEqual(
                            abs(board["width"] - board["height"]),
                            1.5,
                            f"Chessboard lost square geometry at {width}px in {route}",
                        )

                    self.page.screenshot(
                        path=str(screenshot_dir / f"{route}-{width}.png"),
                        full_page=True,
                        animations="disabled",
                    )

    def test_navigation_exposes_active_workspace_and_unknown_route_falls_back_to_ai(self):
        expected = {"ai": "Play vs AI", "local": "Local", "online": "Online",
                    "analysis": "Analysis", "history": "History", "settings": "Settings"}
        for route, label in expected.items():
            self.page.goto(f"{BASE_URL}/#{route}", wait_until="networkidle")
            self.assertEqual(self.page.get_by_role("button", name=label).get_attribute("aria-current"), "page", route)
        self.page.goto(f"{BASE_URL}/#not-a-workspace", wait_until="networkidle")
        self.assertEqual(self.heading(), "Play vs Stockfish.")
        self.assertEqual(self.page.get_by_role("button", name="Play vs AI").get_attribute("aria-current"), "page")

    def test_keyboard_navigation_moves_between_workspaces(self):
        self.page.goto(f"{BASE_URL}/#ai", wait_until="networkidle")
        local = self.page.get_by_role("button", name="Local", exact=True)
        local.focus()
        self.page.keyboard.press("Enter")
        self.assertEqual(self.heading(), "Local match.")
        self.assertEqual(local.get_attribute("aria-current"), "page")

    def test_local_game_session_survives_utility_navigation_and_history(self):
        self.page.goto(f"{BASE_URL}/#local", wait_until="networkidle")
        self.page.get_by_role("button", name="e2 white p").click()
        self.page.get_by_role("button", name="e4").click()
        self.page.get_by_role("button", name="Analysis").click()
        self.assertEqual(self.heading(), "Position analysis.")
        self.page.get_by_role("button", name="Settings").click()
        self.assertEqual(self.heading(), "Player settings.")
        self.page.get_by_role("button", name="Local", exact=True).click()
        self.assertEqual(self.page.locator(".square").count(), 64)
        self.page.get_by_role("button", name="History").click()
        self.assertTrue(self.page.locator(".history-card").get_by_text("e4").is_visible())
        self.page.go_back()
        self.page.wait_for_function("location.hash === '#local'")
        self.assertEqual(self.page.locator(".square").count(), 64)

    def test_online_workspace_can_be_left_for_analysis_and_reopened(self):
        self.page.goto(f"{BASE_URL}/#online", wait_until="networkidle")
        self.assertTrue(self.page.locator(".multiplayer-panel").is_visible())
        self.page.get_by_role("button", name="Analysis").click()
        self.assertEqual(self.heading(), "Position analysis.")
        self.page.get_by_role("button", name="Online", exact=True).click()
        self.assertEqual(self.heading(), "Play online.")
        self.assertTrue(self.page.locator(".multiplayer-panel").is_visible())

    def test_extracted_board_retains_square_selection_and_move_interaction(self):
        self.page.goto(f"{BASE_URL}/#local", wait_until="networkidle")
        self.assertEqual(self.page.locator('[aria-label="Chess board"] button').count(), 64)
        self.page.get_by_role("button", name="e2 white p").click()
        self.assertIn("selected", self.page.get_by_role("button", name="e2 white p").get_attribute("class"))
        self.page.get_by_role("button", name="e4").click()
        self.page.get_by_role("button", name="e4 white p").wait_for()
        self.page.get_by_role("button", name="History").click()
        self.assertTrue(self.page.locator(".history-card").get_by_text("e4").is_visible())

    def test_flipped_board_preserves_64_accessible_squares_and_move_input(self):
        self.page.goto(f"{BASE_URL}/#local", wait_until="networkidle")
        self.page.get_by_role("button", name="Flip board").click()
        self.assertEqual(self.page.locator('[aria-label="Chess board"] button').count(), 64)
        self.page.get_by_role("button", name="e2 white p").click()
        self.page.get_by_role("button", name="e4").click()
        self.page.get_by_role("button", name="e4 white p").wait_for()

    def test_all_six_pages_render_directly_from_deep_link(self):
        expected = {
            "ai": "Play vs Stockfish.",
            "local": "Local match.",
            "online": "Play online.",
            "analysis": "Position analysis.",
            "history": "Move history.",
            "settings": "Player settings.",
        }
        for route, heading in expected.items():
            with self.subTest(route=route):
                self.page.goto(f"{BASE_URL}/#{route}", wait_until="networkidle")
                self.assertEqual(self.heading(), heading)

    def test_unknown_and_empty_hash_fall_back_to_ai_workspace(self):
        for fragment in ("#garbage", "#/not-a-route", "#", ""):
            self.page.goto(f"{BASE_URL}/{fragment}", wait_until="networkidle")
            self.assertEqual(self.heading(), "Play vs Stockfish.")
            self.assertTrue(self.page.locator(".mode-options").is_visible())

    def test_ai_controls_never_leak_into_other_workspaces(self):
        for route in ("local", "online", "analysis", "history", "settings"):
            self.page.goto(f"{BASE_URL}/#{route}", wait_until="networkidle")
            self.assertEqual(self.page.locator(".mode-options").count(), 0, route)
            self.assertEqual(self.page.get_by_text("AI STRENGTH").count(), 0, route)

    def test_online_lobby_is_exclusive_to_online_workspace(self):
        for route in ("ai", "local", "analysis", "history", "settings"):
            self.page.goto(f"{BASE_URL}/#{route}", wait_until="networkidle")
            self.assertEqual(self.page.locator(".multiplayer-panel").count(), 0, route)
        self.page.goto(f"{BASE_URL}/#online", wait_until="networkidle")
        self.assertEqual(self.page.locator(".multiplayer-panel").count(), 1)
        self.assertTrue(self.page.get_by_role("heading", name="Multiplayer").is_visible())

    def test_analysis_panel_is_exclusive_and_has_all_depth_edges(self):
        for route in ("ai", "local", "online", "history", "settings"):
            self.page.goto(f"{BASE_URL}/#{route}", wait_until="networkidle")
            self.assertEqual(self.page.locator(".analysis-card").count(), 0, route)
        self.page.goto(f"{BASE_URL}/#analysis", wait_until="networkidle")
        self.assertEqual(self.page.locator(".analysis-card").count(), 1)
        depth_options = self.page.locator(".analysis-card .depth-option")
        self.assertEqual(depth_options.count(), 5)
        rendered_depth_labels = self.page.locator(".analysis-card .depth-option").all_text_contents()
        for depth in ("Quick", "Standard", "Deep", "Very deep", "Maximum"):
            self.assertTrue(any(depth in label for label in rendered_depth_labels), depth)


    def test_analysis_candidate_preview_is_non_destructive_and_keyboard_accessible(self):
        initial_fen = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1"
        payload = {
            "fen": initial_fen,
            "bestMove": "e2e4",
            "score": {"kind": "centipawns", "value": 32, "perspective": "side-to-move"},
            "depth": 15,
            "nodes": 123456,
            "timeMs": 850,
            "principalVariation": ["e2e4", "e7e5"],
            "lines": [
                {"rank": 1, "move": "e2e4", "score": {"kind": "centipawns", "value": 32, "perspective": "side-to-move"}, "depth": 15, "nodes": 123456, "timeMs": 850, "moves": ["e2e4", "e7e5"]},
                {"rank": 2, "move": "d2d4", "score": {"kind": "centipawns", "value": 18, "perspective": "side-to-move"}, "depth": 15, "nodes": 123456, "timeMs": 850, "moves": ["d2d4", "d7d5"]},
            ],
        }
        self.page.route("**/api/analysis", lambda route: route.fulfill(status=200, content_type="application/json", body=__import__("json").dumps(payload)))
        self.page.goto(f"{BASE_URL}/#analysis", wait_until="networkidle")
        self.page.get_by_role("button", name="Analyse position").click()
        self.page.get_by_role("button", name="e2e4").wait_for()
        self.assertTrue(self.page.get_by_text("+0.32 pawns").is_visible())
        self.page.get_by_role("button", name="e2e4").click()
        self.assertTrue(self.page.get_by_role("region", name="Variation preview, line 1").is_visible())
        self.page.get_by_role("button", name="Next variation move").click()
        self.page.get_by_role("button", name="e4 white p").wait_for()
        self.page.get_by_role("button", name="Return to game").click()
        self.page.get_by_role("button", name="e2 white p").wait_for()
        self.assertEqual(self.page.locator(".history-card").count(), 0)
        self.assertTrue(self.page.get_by_role("button", name="e2 white p").is_visible())

    def test_analysis_depth_selection_and_empty_error_states_remain_clear(self):
        self.page.goto(f"{BASE_URL}/#analysis", wait_until="networkidle")
        depth = self.page.get_by_role("button", name="Very deep")
        depth.click()
        self.assertEqual(depth.get_attribute("aria-pressed"), "true")
        self.page.get_by_role("button", name="Analyse position").click()
        alert = self.page.get_by_role("alert")
        alert.wait_for(state="visible", timeout=5000)
        self.assertIn("Engine unavailable", alert.inner_text())

    def test_history_hides_board_but_retains_move_list_workspace(self):
        self.page.goto(f"{BASE_URL}/#history", wait_until="networkidle")
        self.assertEqual(self.page.locator('[aria-label="Chess board"]').count(), 0)
        self.assertEqual(self.page.locator(".game-card").count(), 0)
        self.assertEqual(self.page.locator(".history-card").count(), 1)
        self.assertTrue(self.page.get_by_text("Your moves will appear here.").is_visible())


    def test_settings_save_player_name_and_bot_rating_across_reload(self):
        self.page.goto(f"{BASE_URL}/#settings", wait_until="networkidle")
        self.page.locator(".player-settings input").fill("Test Player")
        rating = self.page.locator(".player-settings select").nth(1)
        rating.select_option("1900")
        self.page.reload(wait_until="networkidle")
        self.assertEqual(self.page.locator(".player-settings input").input_value(), "Test Player")
        self.assertEqual(self.page.locator(".player-settings select").nth(1).input_value(), "1900")
        self.assertEqual(self.page.evaluate("localStorage.getItem('king-chess.ai-rating')"), "1900")
        self.assertEqual(self.page.evaluate("localStorage.getItem('king-chess.player-name')"), "Test Player")

    def test_evaluation_bar_preference_is_independent_and_persistent(self):
        self.page.goto(f"{BASE_URL}/#settings", wait_until="networkidle")
        switches = self.page.get_by_role("switch")
        self.assertEqual(switches.count(), 2)
        evaluation_switch = switches.nth(1)
        evaluation_switch.click()
        self.assertEqual(evaluation_switch.get_attribute("aria-checked"), "false")
        self.page.reload(wait_until="networkidle")
        self.assertEqual(self.page.get_by_role("switch").nth(1).get_attribute("aria-checked"), "false")
        self.page.goto(f"{BASE_URL}/#local", wait_until="networkidle")
        self.assertEqual(self.page.locator(".evaluation-bar-column").count(), 0)

    def test_bot_rating_buttons_offer_presets_and_maximum(self):
        self.page.goto(f"{BASE_URL}/#ai", wait_until="networkidle")
        for rating in ("1320", "1500", "1700", "1900", "2100", "2300", "2500", "2800", "3100", "Maximum"):
            self.assertEqual(self.page.get_by_role("button", name=rating, exact=True).count(), 1)
        self.page.get_by_role("button", name="1900", exact=True).click()
        self.assertEqual(self.page.evaluate("localStorage.getItem('king-chess.ai-rating')"), "1900")


    def test_selected_bot_rating_is_sent_to_analysis_endpoint(self):
        payloads = []
        def capture_analysis(route):
            payloads.append(route.request.post_data_json)
            route.fulfill(status=503, content_type="application/json", body='{"error":"Expected test engine failure"}')
        self.page.route("**/api/analysis", capture_analysis)
        self.page.goto(f"{BASE_URL}/#ai", wait_until="networkidle")
        self.page.get_by_role("button", name="1900", exact=True).click()
        self.page.get_by_role("button", name="e2 white p").click()
        with self.page.expect_request("**/api/analysis", timeout=5000) as request_info:
            self.page.get_by_role("button", name="e4").click()
        self.assertTrue(payloads, "AI request should be sent after the human move.")
        self.assertEqual(request_info.value.post_data_json["elo"], 1900)
        self.assertEqual(request_info.value.post_data_json["depth"], 22)

    def test_local_move_survives_navigation_to_history_and_back(self):
        self.page.goto(f"{BASE_URL}/#local", wait_until="networkidle")
        self.page.get_by_role("button", name="e2 white p").click()
        self.page.get_by_role("button", name="e4").click()
        self.page.get_by_role("button", name="History").click()
        self.page.locator(".history-card").get_by_text("e4").wait_for(state="visible", timeout=3000)
        self.page.get_by_role("button", name="Local").click()
        self.assertEqual(self.page.locator(".square").count(), 64)
        self.page.get_by_role("button", name="History").click()
        self.page.locator(".history-card").get_by_text("e4").wait_for(state="visible", timeout=3000)

    def test_browser_back_and_forward_keep_route_and_active_heading_in_sync(self):
        self.page.goto(f"{BASE_URL}/#local", wait_until="networkidle")
        self.page.get_by_role("button", name="Analysis").click()
        self.assertEqual(self.heading(), "Position analysis.")
        self.page.go_back()
        self.page.wait_for_function("location.hash === '#local'")
        self.assertEqual(self.heading(), "Local match.")
        self.page.go_forward()
        self.page.wait_for_function("location.hash === '#analysis'")
        self.assertEqual(self.heading(), "Position analysis.")

    def test_every_board_square_is_accessible_and_board_has_exactly_64_squares(self):
        self.page.goto(f"{BASE_URL}/#local", wait_until="networkidle")
        squares = self.page.locator('[aria-label^="a"], [aria-label^="b"], [aria-label^="c"], [aria-label^="d"], [aria-label^="e"], [aria-label^="f"], [aria-label^="g"], [aria-label^="h"]')
        self.assertEqual(squares.count(), 64)
        self.assertEqual(self.page.locator('[aria-label="Chess board"] button').count(), 64)

    def test_mobile_navigation_and_board_remain_inside_viewport(self):
        self.page.set_viewport_size({"width": 320, "height": 740})
        self.page.goto(f"{BASE_URL}/#local", wait_until="networkidle")
        self.assertTrue(self.page.locator(".app-nav").is_visible())
        board = self.page.locator(".board-frame").bounding_box()
        self.assertIsNotNone(board)
        self.assertGreater(board["width"], 200)
        self.assertLessEqual(board["x"] + board["width"], 320.5)
        # Horizontal scrolling is allowed inside the nav, but not on the document.
        self.assertLessEqual(
            self.page.evaluate("document.documentElement.scrollWidth"),
            self.page.evaluate("document.documentElement.clientWidth") + 1,
        )

    def test_repeated_route_switching_does_not_duplicate_navigation_or_board(self):
        for _ in range(5):
            for route in ("ai", "local", "online", "analysis", "history", "settings"):
                self.page.goto(f"{BASE_URL}/#{route}", wait_until="domcontentloaded")
                self.assertEqual(self.page.locator(".app-nav").count(), 1)
                self.assertEqual(self.page.locator(".page-heading").count(), 1)
                if route in ("history", "settings"):
                    self.assertEqual(self.page.locator('[aria-label="Chess board"]').count(), 0)
                else:
                    self.assertEqual(self.page.locator('[aria-label="Chess board"]').count(), 1)


    def test_switching_ai_side_exits_variation_preview_and_unlocks_board(self):
        result = {
            "fen": "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
            "bestMove": "e7e5",
            "score": {"kind": "centipawns", "value": 20, "perspective": "side-to-move"},
            "depth": 15,
            "nodes": 100,
            "timeMs": 10,
            "principalVariation": ["e2e4", "e7e5"],
            "lines": [{
                "rank": 1,
                "move": "e2e4",
                "score": {"kind": "centipawns", "value": 20, "perspective": "side-to-move"},
                "depth": 15,
                "nodes": 100,
                "timeMs": 10,
                "moves": ["e2e4", "e7e5"],
            }],
        }
        self.page.route(
            "**/api/analysis",
            lambda route: route.fulfill(status=200, content_type="application/json", body=__import__("json").dumps(result)),
        )
        self.page.goto(f"{BASE_URL}/#analysis", wait_until="networkidle")
        self.page.get_by_role("button", name="Analyse position").click()
        self.page.get_by_role("button", name="e2e4").wait_for(timeout=5000)
        self.page.get_by_role("button", name="e2e4").click()
        self.assertTrue(self.page.locator(".variation-preview").is_visible())

        self.page.get_by_role("button", name="Play vs AI").click()
        self.page.get_by_role("button", name="White", exact=True).click()
        self.assertEqual(self.page.locator(".variation-preview").count(), 0)

        self.page.get_by_role("button", name="e2 white p", exact=True).click()
        self.page.get_by_role("button", name="e4", exact=True).click()
        self.page.get_by_role("button", name="e4 white p", exact=True).wait_for()

    def test_manual_analysis_is_cancelled_when_workspace_changes(self):
        pending_routes = []
        self.page.route("**/api/analysis", lambda route: pending_routes.append(route))
        self.page.goto(f"{BASE_URL}/#analysis", wait_until="networkidle")
        with self.page.expect_request("**/api/analysis", timeout=5000):
            self.page.get_by_role("button", name="Analyse position").click()
        self.assertEqual(len(pending_routes), 1)
        self.assertTrue(self.page.get_by_role("button", name="Analysing…").is_visible())

        # Changing workspace invalidates and aborts the pending manual request.
        self.page.get_by_role("button", name="Play vs AI").click()
        self.page.get_by_role("button", name="Black", exact=True).click()
        self.assertEqual(self.heading(), "Play vs Stockfish.")
        self.assertEqual(self.page.locator(".analysis-result").count(), 0)
        self.assertEqual(self.page.get_by_role("button", name="Analysing…").count(), 0)

        # A late completion must not restore results from the old workspace.
        try:
            pending_routes[0].fulfill(
                status=200,
                content_type="application/json",
                body='{"bestMove":"e2e4","score":{"kind":"centipawns","value":30,"perspective":"side-to-move"},"depth":15,"nodes":100,"timeMs":10,"principalVariation":["e2e4"],"lines":[]}',
            )
        except Exception:
            # The browser may already have closed the intercepted request on abort.
            pass
        self.assertEqual(self.page.locator(".analysis-result").count(), 0)

    def _assert_promotion_choice_and_undo(self, piece, expected_label):
        moves = (
            ("a2 white p", "a4"),
            ("h7 black p", "h5"),
            ("a4 white p", "a5"),
            ("h5 black p", "h4"),
            ("a5 white p", "a6"),
            ("h4 black p", "h3"),
            ("a6 white p", "b7 black p"),
            ("h3 black p", "g2 white p"),
            ("b7 white p", "a8 black r"),
        )
        for source, target in moves:
            self.page.get_by_role("button", name=source, exact=True).click()
            self.page.get_by_role("button", name=target, exact=True).click()

        dialog = self.page.get_by_role("dialog", name="Promote pawn")
        self.assertTrue(dialog.is_visible())
        for option in ("Queen", "Rook", "Bishop", "Knight"):
            self.assertEqual(
                dialog.get_by_role("button", name=f"Promote to {option}").count(),
                1,
            )

        dialog.get_by_role("button", name=f"Promote to {piece}").click()
        self.page.get_by_role("button", name=expected_label, exact=True).wait_for()
        self.page.get_by_role("button", name="Undo").click()
        self.page.get_by_role("button", name="b7 white p", exact=True).wait_for()
        self.page.get_by_role("button", name="a8 black r", exact=True).wait_for()

    def test_promotion_to_queen_and_undo(self):
        self.assertEqual(self.heading(), "Play vs Stockfish.")
        self.page.goto(f"{BASE_URL}/#local", wait_until="networkidle")
        self._assert_promotion_choice_and_undo("Queen", "a8 white q")

    def test_promotion_to_rook_and_undo(self):
        self.page.goto(f"{BASE_URL}/#local", wait_until="networkidle")
        self._assert_promotion_choice_and_undo("Rook", "a8 white r")

    def test_promotion_to_bishop_and_undo(self):
        self.page.goto(f"{BASE_URL}/#local", wait_until="networkidle")
        self._assert_promotion_choice_and_undo("Bishop", "a8 white b")

    def test_promotion_to_knight_and_undo(self):
        self.page.goto(f"{BASE_URL}/#local", wait_until="networkidle")
        self._assert_promotion_choice_and_undo("Knight", "a8 white n")

    def test_cancelling_promotion_does_not_change_position(self):
        self.page.goto(f"{BASE_URL}/#local", wait_until="networkidle")
        moves = (
            ("a2 white p", "a4"), ("h7 black p", "h5"),
            ("a4 white p", "a5"), ("h5 black p", "h4"),
            ("a5 white p", "a6"), ("h4 black p", "h3"),
            ("a6 white p", "b7 black p"), ("h3 black p", "g2 white p"),
            ("b7 white p", "a8 black r"),
        )
        for source, target in moves:
            self.page.get_by_role("button", name=source, exact=True).click()
            self.page.get_by_role("button", name=target, exact=True).click()
        self.page.get_by_role("dialog", name="Promote pawn").get_by_role("button", name="Cancel move").click()
        self.page.get_by_role("button", name="b7 white p", exact=True).wait_for()
        self.page.get_by_role("button", name="a8 black r", exact=True).wait_for()
        self.assertEqual(self.page.get_by_role("dialog", name="Promote pawn").count(), 0)





    def test_settings_controls_have_names_and_persist_preferences(self):
        self.page.goto(f"{BASE_URL}/#settings", wait_until="networkidle")
        analysis = self.page.get_by_role("switch", name="Position analysis")
        evaluation = self.page.get_by_role("switch", name="Evaluation bar")
        self.assertEqual(analysis.get_attribute("aria-checked"), "true")
        self.assertEqual(evaluation.get_attribute("aria-checked"), "true")

        self.page.locator(".settings-field input").fill("Knight Player")
        selects = self.page.locator(".settings-field select")
        selects.nth(0).select_option("w")
        selects.nth(1).select_option("1900")
        analysis.click()
        evaluation.click()
        self.page.reload(wait_until="networkidle")

        self.assertEqual(self.page.locator(".settings-field input").input_value(), "Knight Player")
        self.assertEqual(self.page.locator(".settings-field select").nth(0).input_value(), "w")
        self.assertEqual(self.page.locator(".settings-field select").nth(1).input_value(), "1900")
        self.assertEqual(self.page.get_by_role("switch", name="Position analysis").get_attribute("aria-checked"), "false")
        self.assertEqual(self.page.get_by_role("switch", name="Evaluation bar").get_attribute("aria-checked"), "false")

    def test_ai_choice_controls_expose_pressed_state_and_analysis_switch_name(self):
        self.page.goto(f"{BASE_URL}/#ai", wait_until="networkidle")
        white = self.page.get_by_role("button", name="White", exact=True)
        black = self.page.get_by_role("button", name="Black", exact=True)
        self.assertEqual(white.get_attribute("aria-pressed"), "true")
        self.assertEqual(black.get_attribute("aria-pressed"), "false")
        black.click()
        self.assertEqual(white.get_attribute("aria-pressed"), "false")
        self.assertEqual(black.get_attribute("aria-pressed"), "true")
        self.assertEqual(self.page.get_by_role("switch", name="Position analysis").get_attribute("aria-checked"), "true")

    def test_settings_select_and_switch_have_visible_keyboard_focus(self):
        self.page.goto(f"{BASE_URL}/#settings", wait_until="networkidle")
        rating = self.page.locator(".settings-field select").nth(1)
        rating.focus()
        self.assertEqual(rating.evaluate("(element) => getComputedStyle(element).outlineStyle"), "solid")
        toggle = self.page.get_by_role("switch", name="Evaluation bar")
        toggle.focus()
        self.assertEqual(toggle.evaluate("(element) => getComputedStyle(element).outlineStyle"), "solid")


if __name__ == "__main__":
    unittest.main(verbosity=2)

    def test_online_lobby_exposes_connection_state_and_disables_commands_until_connected(self):
        self.page.goto(f"{BASE_URL}/#online", wait_until="networkidle")
        connection = self.page.locator(".connection-label")
        self.assertTrue(connection.is_visible())
        self.assertIn(connection.inner_text(), ("Connecting to game server", "Game server unavailable", "Connection interrupted · retrying"))
        self.assertTrue(self.page.get_by_role("button", name="Create room").is_disabled())
        self.assertTrue(self.page.get_by_role("button", name="Join room").is_disabled())
        self.assertTrue(self.page.get_by_label("YOUR DISPLAY NAME").is_visible())
        self.assertTrue(self.page.get_by_label("Invite code").is_visible())

    def test_online_workspace_uses_accessible_room_heading_and_status_region(self):
        self.page.goto(f"{BASE_URL}/#online", wait_until="networkidle")
        self.assertTrue(self.page.get_by_role("heading", name="Multiplayer").is_visible())
        self.assertTrue(self.page.locator(".connection-label").is_visible())
        self.assertTrue(self.page.locator(".online-lobby").is_visible())

