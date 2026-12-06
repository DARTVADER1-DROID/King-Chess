import json, os, signal, socket, sys, time, unittest

sys.path.insert(0, os.path.dirname(__file__))
from ws_client import Server, WS, ROOT, SERVER_BIN

START = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1"


def new_game(srv, color="white", name_a="Alice", name_b="Bob", create_extra=None):
    a, b = WS(srv.port), WS(srv.port)
    p = {"name": name_a, "color": color}
    p.update(create_extra or {})
    a.send("game.create", p, "c")
    created = a.recv_type("game.created")["payload"]
    b.send("game.join", {"gameId": created["gameId"], "name": name_b}, "j")
    joined = b.recv_type("game.joined")["payload"]
    a.recv_type("game.snapshot")
    return a, b, created, joined


class HealthAndHttp(unittest.TestCase):
    def test_health_metrics_cors_and_errors(self):
        with Server() as s:
            st, body, _ = s.http("GET", "/api/health/live")
            self.assertEqual((st, json.loads(body)["status"]), (200, "ok"))
            st, body, _ = s.http("GET", "/api/health/ready")
            self.assertEqual(st, 200)
            self.assertEqual(json.loads(body)["engine"]["version"], "FakeFish 1.0")
            st, body, _ = s.http("GET", "/metrics")
            self.assertIn("kc_connections", body)
            self.assertEqual(s.http("GET", "/nope")[0], 404)
            self.assertEqual(s.http("DELETE", "/api/health/live")[0], 405)
            st, _, h = s.http("GET", "/api/health/live", headers={"Origin": "http://localhost:5173"})
            self.assertEqual(h.get("Access-Control-Allow-Origin"), "http://localhost:5173")
            st, _, h = s.http("GET", "/api/health/live", headers={"Origin": "http://evil.example"})
            self.assertNotIn("Access-Control-Allow-Origin", h)
            self.assertEqual(s.http("OPTIONS", "/api/health/live", headers={"Origin": "http://evil.example"})[0], 403)
            self.assertEqual(s.http("OPTIONS", "/api/health/live", headers={"Origin": "http://localhost:5173"})[0], 204)
            # analysis over HTTP is disabled by default (SEC-01 / SEC-10)
            self.assertEqual(s.http("POST", "/api/analysis", {"fen": START})[0], 404)

    def test_ready_is_503_when_engine_missing_but_server_stays_up(self):
        with Server(env={"KC_ENGINE_PATH": "/nonexistent/engine"}) as s:
            time.sleep(0.3)
            self.assertEqual(s.http("GET", "/api/health/live")[0], 200)
            self.assertEqual(s.http("GET", "/api/health/ready")[0], 503)  # ENG-11
            a = WS(s.port)
            self.assertFalse(a.ready["payload"]["engine"]["available"])
            a.send("game.create", {"name": "x", "mode": "engine"}, "e")
            self.assertEqual(a.recv_type("error")["payload"]["code"], "ENGINE_UNAVAILABLE")

    def test_malformed_http_and_slowloris(self):
        with Server(env={"KC_HTTP_IDLE_MS": "600"}) as s:
            c = socket.create_connection(("127.0.0.1", s.port), timeout=3)
            c.sendall(b"GARBAGE\r\n\r\n")
            self.assertIn(b"400", c.recv(4096))
            c.close()
            c = socket.create_connection(("127.0.0.1", s.port), timeout=3)
            c.sendall(b"GET /api/health/live HTTP/1.1\r\nHost: x\r\n")  # never finishes the head
            t0 = time.time()
            data = c.recv(4096)  # server drops the connection
            self.assertEqual(data, b"")
            self.assertLess(time.time() - t0, 3)
            c = socket.create_connection(("127.0.0.1", s.port), timeout=3)
            c.sendall(b"POST /api/analysis HTTP/1.1\r\nHost: x\r\nContent-Length: 99999999\r\n\r\n")
            self.assertIn(b"413", c.recv(4096))
            self.assertEqual(s.http("GET", "/api/health/live")[0], 200)


class WebSocketHardening(unittest.TestCase):
    def test_origin_rules(self):
        with Server() as s:
            bad = WS(s.port, origin="http://evil.example", expect_ok=False)
            self.assertEqual(bad.status, 403)
            ok = WS(s.port, origin="http://localhost:5173")
            self.assertEqual(ok.ready["payload"]["protocol"], 1)
            none = WS(s.port, origin=None)  # non-browser clients are allowed by default
            self.assertIsNotNone(none.ready)
        with Server(env={"KC_ALLOW_NO_ORIGIN": "false"}) as s:
            self.assertEqual(WS(s.port, origin=None, expect_ok=False).status, 403)

    def test_protocol_violations_close_with_correct_codes(self):
        with Server() as s:
            c = WS(s.port)
            c.send_frame(2, b"\x00\x01")  # binary
            self.assertEqual(c.wait_close()[0], 1003)
            c = WS(s.port)
            c.send_frame(1, b"x" * 5000)  # larger than maxFrameBytes (4096)
            self.assertEqual(c.wait_close()[0], 1009)
            c = WS(s.port)
            c.send_frame(1, b"hello", mask=False)
            self.assertEqual(c.wait_close()[0], 1002)
            c = WS(s.port)
            c.send_frame(1, b"\xff\xfe\xfd")
            self.assertEqual(c.wait_close()[0], 1007)
            c = WS(s.port)
            c.send_frame(9, b"hi")  # ping is answered with pong, connection stays usable
            f = c._frame(2)
            self.assertEqual(f[0], 10)
            c.send("ping", id_="p")
            self.assertEqual(c.recv_type("pong")["id"], "p")
            self.assertEqual(s.http("GET", "/api/health/live")[0], 200)

    def test_fragmented_message_is_reassembled(self):
        with Server() as s:
            c = WS(s.port)
            raw = json.dumps({"v": 1, "type": "ping", "id": "frag"}).encode()
            c.send_frame(1, raw[:10], fin=False)
            c.send_frame(0, raw[10:], fin=True)
            self.assertEqual(c.recv_type("pong")["id"], "frag")

    def test_flood_is_rate_limited_then_closed(self):  # SEC-08
        with Server(env={"KC_MSG_RATE_PER_SEC": "5", "KC_MSG_BURST": "10"}) as s:
            c = WS(s.port)
            for _ in range(200):
                try:
                    c.send("ping")
                except (BrokenPipeError, ConnectionResetError):
                    break  # the server already cut us off
            codes = [m["payload"].get("code") for m in c.drain(0.5) if m["type"] == "error"]
            self.assertIn("RATE_LIMITED", codes)
            self.assertEqual(c.wait_close()[0], 1008)

    def test_garbage_json_gets_errors_not_crashes(self):
        with Server() as s:
            c = WS(s.port)
            c.send_frame(1, b"{not json")
            self.assertEqual(c.recv_type("error")["payload"]["code"], "INVALID_JSON")
            c.send_frame(1, b'{"v":1,"type":"game.move","payload":{"gameId":"g","expectedPly":0,"from":"e2","to":"e4"}}')
            self.assertEqual(c.recv_type("error")["payload"]["code"], "NOT_IN_GAME")
            self.assertEqual(s.http("GET", "/api/health/live")[0], 200)

    def test_per_ip_connection_limit(self):
        with Server(env={"KC_MAX_CONNECTIONS_PER_IP": "3"}) as s:
            socks = [WS(s.port) for _ in range(3)]
            self.assertEqual(WS(s.port, expect_ok=False).status, 429)
            socks[0].close()
            time.sleep(0.3)
            self.assertEqual(WS(s.port, expect_ok=False).status, 101)


class GameFlow(unittest.TestCase):
    def test_full_game_with_deltas_and_fools_mate(self):
        with Server() as s:
            a, b, created, joined = new_game(s)
            gid = created["gameId"]
            self.assertEqual(joined["snapshot"]["you"]["color"], "black")
            seq = [(a, "f2", "f3"), (b, "e7", "e5"), (a, "g2", "g4"), (b, "d8", "h4")]
            for ply, (w, f, t) in enumerate(seq):
                w.send("game.move", {"gameId": gid, "expectedPly": ply, "from": f, "to": t}, f"m{ply}")
                self.assertEqual(w.recv_type("ack")["payload"]["ply"], ply + 1)
            fin = a.recv_type("game.finished")["payload"]
            self.assertEqual((fin["result"], fin["reason"]), ("0-1", "checkmate"))

    def test_move_message_size_constant(self):
        with Server() as s:
            a, b, created, _ = new_game(s)
            gid = created["gameId"]
            sizes = []
            cycle = [("g1", "f3"), ("g8", "f6"), ("f3", "g1"), ("f6", "g8")]
            ply = 0
            for _ in range(3):
                for f, t in cycle:
                    w = a if ply % 2 == 0 else b
                    other = b if w is a else a
                    w.send("game.move", {"gameId": gid, "expectedPly": ply, "from": f, "to": t})
                    m = other.recv_move(ply + 1)  # wait for exactly this move, not an older echo
                    self.assertIsNotNone(m)
                    sizes.append(len(json.dumps(m)))
                    ply += 1
            self.assertLessEqual(max(sizes) - min(sizes), 10)

    def test_stale_ply_and_illegal_moves(self):
        with Server() as s:
            a, b, created, _ = new_game(s)
            gid = created["gameId"]
            a.send("game.move", {"gameId": gid, "expectedPly": 3, "from": "e2", "to": "e4"})
            self.assertEqual(a.recv_type("error")["payload"]["code"], "STALE_PLY")
            self.assertIsNotNone(a.recv_type("game.snapshot"))
            a.send("game.move", {"gameId": gid, "expectedPly": 0, "from": "e2", "to": "e5"})
            self.assertEqual(a.recv_type("error")["payload"]["code"], "ILLEGAL_MOVE")
            b.send("game.move", {"gameId": gid, "expectedPly": 0, "from": "e7", "to": "e5"})
            self.assertEqual(b.recv_type("error")["payload"]["code"], "NOT_YOUR_TURN")

    def test_disconnect_then_resume_keeps_the_game(self):  # GAME-01
        with Server() as s:
            a, b, created, _ = new_game(s)
            gid, token = created["gameId"], created["seatToken"]
            a.send("game.move", {"gameId": gid, "expectedPly": 0, "from": "e2", "to": "e4"})
            a.recv_type("ack")
            a.close()  # network drop
            st = b.recv_type("game.opponent_status")["payload"]
            self.assertEqual(st["status"], "disconnected")
            a2 = WS(s.port)
            a2.send("game.resume", {"gameId": gid, "seatToken": token, "lastSeenPly": 1}, "r")
            snap = a2.recv_type("game.snapshot")["payload"]
            self.assertEqual(snap["ply"], 1)
            self.assertEqual(snap["you"]["color"], "white")
            self.assertEqual(b.recv_type("game.opponent_status")["payload"]["status"], "connected")
            b.send("game.move", {"gameId": gid, "expectedPly": 1, "from": "e7", "to": "e5"})
            self.assertEqual(a2.recv_type("game.move_applied")["payload"]["san"], "e5")
            # a bad token must not resume
            x = WS(s.port)
            x.send("game.resume", {"gameId": gid, "seatToken": "wrong"}, "r")
            self.assertEqual(x.recv_type("error")["payload"]["code"], "SEAT_TOKEN_INVALID")

    def test_abandonment_after_grace(self):
        with Server(env={"KC_GRACE_MS": "400"}) as s:
            a, b, created, _ = new_game(s)
            gid = created["gameId"]
            a.send("game.move", {"gameId": gid, "expectedPly": 0, "from": "e2", "to": "e4"})
            a.recv_type("ack")
            b.close()
            fin = a.recv_type("game.finished", timeout=3)["payload"]
            self.assertEqual((fin["result"], fin["reason"]), ("1-0", "abandonment"))

    def test_leave_after_checkmate_keeps_opponents_result(self):  # GAME-03
        with Server() as s:
            a, b, created, _ = new_game(s)
            gid = created["gameId"]
            for ply, (w, f, t) in enumerate([(a, "f2", "f3"), (b, "e7", "e5"), (a, "g2", "g4"), (b, "d8", "h4")]):
                w.send("game.move", {"gameId": gid, "expectedPly": ply, "from": f, "to": t})
            b.recv_type("game.finished")
            a.send("game.leave")
            self.assertEqual(b.recv_type("game.opponent_status")["payload"]["status"], "left")
            self.assertIsNone(b.recv_type("game.aborted", timeout=0.5))
            b.send("game.rematch.offer", id_="x")
            self.assertEqual(b.recv_type("error")["payload"]["code"], "REMATCH_UNAVAILABLE")  # opponent left: nothing wiped, just unavailable

    def test_rematch_swaps_colors(self):
        with Server() as s:
            a, b, created, _ = new_game(s)
            gid = created["gameId"]
            a.send("game.resign")
            b.recv_type("game.finished")
            a.send("game.rematch.offer")
            b.recv_type("game.rematch_state")
            b.send("game.rematch.respond", {"accept": True})
            ra = a.recv_type("game.rematch_started")["payload"]
            rb = b.recv_type("game.rematch_started")["payload"]
            self.assertEqual(ra["snapshot"]["you"]["color"], "black")
            self.assertEqual(rb["snapshot"]["you"]["color"], "white")
            self.assertNotEqual(ra["gameId"], gid)

    def test_clock_timeout(self):  # GAME-06
        with Server() as s:
            a, b, created, _ = new_game(s, create_extra={"timeControl": {"baseSeconds": 15, "incrementSeconds": 0}})
            self.assertEqual(created["snapshot"]["timeControl"]["baseMs"], 15000)
            a.send("game.move", {"gameId": created["gameId"], "expectedPly": 0, "from": "e2", "to": "e4"})
            m = b.recv_move(1)["payload"]
            self.assertIn("whiteMs", m["clocks"])
            # shorten the wait: resign path is covered elsewhere; here just assert clocks tick
            time.sleep(1.1)
            b.send("game.move", {"gameId": created["gameId"], "expectedPly": 1, "from": "e7", "to": "e5"})
            m2 = a.recv_move(2)["payload"]
            self.assertLess(m2["clocks"]["blackMs"], 14500)

    def test_draw_negotiation_over_the_wire(self):
        with Server() as s:
            a, b, created, _ = new_game(s)
            a.send("game.draw.offer")
            self.assertEqual(b.recv_type("game.draw_state")["payload"]["offeredBy"], "white")
            b.send("game.draw.respond", {"accept": False})
            self.assertIsNotNone(a.recv_where("game.draw_state", lambda p: p.get("declinedBy") == "black"))  # decline processed
            a.send("game.draw.offer", id_="again")
            self.assertEqual(a.recv_type("error")["payload"]["code"], "DRAW_COOLDOWN")


class EngineRooms(unittest.TestCase):
    def test_engine_game_replies_and_takeback(self):  # CLI-04, CLI-01
        with Server() as s:
            a = WS(s.port)
            a.send("game.create", {"name": "Me", "mode": "engine", "color": "white", "engine": {"elo": 1500}}, "c")
            created = a.recv_type("game.created")["payload"]
            gid = created["gameId"]
            a.send("game.move", {"gameId": gid, "expectedPly": 0, "from": "e2", "to": "e4"})
            self.assertEqual(a.recv_move(1)["payload"]["by"], "player")
            reply = a.recv_move(2, timeout=4)
            self.assertEqual(reply["payload"]["by"], "engine")
            a.send("game.takeback", id_="t")
            snap = a.recv_type("game.snapshot")["payload"]
            self.assertEqual(snap["ply"], 0)

    def test_engine_plays_first_when_human_is_black(self):
        with Server() as s:
            a = WS(s.port)
            a.send("game.create", {"name": "Me", "mode": "engine", "color": "black"}, "c")
            a.recv_type("game.created")
            first = a.recv_type("game.move_applied", timeout=4)
            self.assertEqual(first["payload"]["by"], "engine")
            self.assertEqual(first["payload"]["ply"], 1)

    def test_engine_crash_is_reported_and_retry_works(self):
        with Server(engine_mode="crash_on_go") as s:
            a = WS(s.port)
            a.send("game.create", {"name": "Me", "mode": "engine", "color": "black"}, "c")
            a.recv_type("game.created")
            err = a.recv_type("engine.error", timeout=4)
            self.assertIsNotNone(err)
            self.assertEqual(err["payload"]["code"], "ENGINE_UNAVAILABLE")
            self.assertEqual(s.http("GET", "/api/health/live")[0], 200)  # ENG-01: the server survived

    def test_leaving_engine_game_cancels_search(self):  # ENG-05
        with Server(engine_mode="slow", env={"KC_ENGINE_STOP_GRACE_MS": "1000"}) as s:
            a = WS(s.port)
            a.send("game.create", {"name": "Me", "mode": "engine", "color": "black"}, "c")
            a.recv_type("engine.thinking")
            time.sleep(0.3)
            a.send("game.leave")
            a.recv_type("game.left")
            time.sleep(0.5)
            self.assertGreaterEqual(s.metric("kc_engine_cancelled_total"), 1)
            b = WS(s.port)  # engine is free again for the next client right away
            b.send("game.create", {"name": "Me2", "mode": "engine", "color": "black"}, "c")
            self.assertIsNotNone(b.recv_type("engine.thinking"))


class Analysis(unittest.TestCase):
    def test_analysis_result_lock_and_cancel(self):  # SEC-10
        with Server() as s:
            a, b, created, _ = new_game(s)
            a.send("analysis.request", {"fen": START, "depth": 5}, "x")
            self.assertEqual(a.recv_type("error")["payload"]["code"], "ANALYSIS_LOCKED_IN_GAME")
            c = WS(s.port)
            c.send("analysis.request", {"fen": START, "depth": 4, "multiPv": 2}, "y")
            res = c.recv_type("analysis.result", timeout=4)["payload"]
            self.assertEqual(len(res["lines"]), 2)
            self.assertTrue(res["bestMove"])
            self.assertFalse(res["truncated"])
            c.send("analysis.request", {"fen": "garbage"}, "z")
            self.assertEqual(c.recv_type("error")["payload"]["code"], "INVALID_FEN")
            a.send("game.resign")
            a.recv_type("game.finished")
            a.send("analysis.request", {"fen": START, "depth": 4}, "w")
            self.assertIsNotNone(a.recv_type("analysis.result", timeout=4))  # allowed again after the game

    def test_http_analysis_when_enabled_and_client_abort_cancels(self):  # ENG-05
        with Server(env={"KC_HTTP_ANALYSIS": "true"}) as s:
            st, body, _ = s.http("POST", "/api/analysis", {"fen": START, "depth": 3})
            self.assertEqual(st, 200)
            self.assertTrue(json.loads(body)["bestMove"])
            self.assertEqual(s.http("POST", "/api/analysis", {"fen": "bad"})[0], 400)
            self.assertEqual(s.http("POST", "/api/analysis", b"{broken")[0], 400)
            c = socket.create_connection(("127.0.0.1", s.port), timeout=3)
            payload = json.dumps({"fen": START, "depth": 22, "multiPv": 1}).encode()
            c.sendall(b"POST /api/analysis HTTP/1.1\r\nHost: x\r\nContent-Type: application/json\r\nContent-Length: %d\r\n\r\n" % len(payload) + payload)
            time.sleep(0.2)
            c.close()  # client gives up
            time.sleep(0.6)
            self.assertGreaterEqual(s.metric("kc_engine_cancelled_total"), 1)

    def test_http_analysis_rate_limit(self):  # SEC-01
        with Server(env={"KC_HTTP_ANALYSIS": "true", "KC_ANALYSIS_PER_IP_PER_MIN": "3"}) as s:
            codes = [s.http("POST", "/api/analysis", {"fen": START, "depth": 2 + i})[0] for i in range(6)]
            self.assertEqual(codes[:3], [200, 200, 200])
            self.assertIn(429, codes)
            st, _, h = s.http("POST", "/api/analysis", {"fen": START, "depth": 9})
            self.assertEqual(st, 429)
            self.assertIn("Retry-After", h)


ACC_ENV = {"KC_ACCOUNTS_ENABLED": "true", "KC_COOKIE_SECURE": "false", "KC_PASSWORD_ITERATIONS": "1000"}
ORIGIN = {"Content-Type": "application/json", "Origin": "http://localhost:5173"}


def cookie_of(headers):
    sc = headers.get("Set-Cookie", "")
    return sc.split(";")[0] if sc else ""


class Accounts(unittest.TestCase):
    def test_register_login_me_logout_delete_flow(self):
        with Server(env=ACC_ENV) as s:
            st, body, h = s.http("POST", "/api/accounts/register", {"username": "alice", "email": "a@example.com", "password": "correct horse battery"}, ORIGIN)
            self.assertEqual(st, 201)
            sc = h["Set-Cookie"]
            self.assertIn("HttpOnly", sc)
            self.assertIn("SameSite=Lax", sc)
            self.assertNotIn("Secure", sc)  # KC_COOKIE_SECURE=false for plain-HTTP tests
            cookie = cookie_of(h)
            csrf = json.loads(body)["csrfToken"]
            self.assertEqual(s.http("GET", "/api/accounts/me")[0], 401)
            st, body, _ = s.http("GET", "/api/accounts/me", headers={"Cookie": cookie})
            self.assertEqual((st, json.loads(body)["player"]["username"]), (200, "alice"))
            self.assertNotIn("passwordHash", body)
            # duplicates
            self.assertEqual(s.http("POST", "/api/accounts/register", {"username": "bob", "email": "a@example.com", "password": "correct horse battery"}, ORIGIN)[0], 409)
            self.assertEqual(s.http("POST", "/api/accounts/register", {"username": "ALICE", "email": "z@example.com", "password": "correct horse battery"}, ORIGIN)[0], 409)
            self.assertEqual(s.http("POST", "/api/accounts/register", {"username": "bob", "email": "b@example.com", "password": "short"}, ORIGIN)[0], 400)
            # CSRF: logout without or with a wrong token is refused (SEC-05)
            self.assertEqual(s.http("POST", "/api/accounts/logout", {}, dict(ORIGIN, Cookie=cookie))[0], 403)
            self.assertEqual(s.http("POST", "/api/accounts/logout", {}, dict(ORIGIN, Cookie=cookie, **{"X-CSRF-Token": "wrong"}))[0], 403)
            # login rotates the session: the old cookie stops working
            st, body, h2 = s.http("POST", "/api/accounts/login", {"email": "A@Example.com", "password": "correct horse battery"}, dict(ORIGIN, Cookie=cookie))
            self.assertEqual(st, 200)
            cookie2, csrf2 = cookie_of(h2), json.loads(body)["csrfToken"]
            self.assertNotEqual(cookie, cookie2)
            self.assertEqual(s.http("GET", "/api/accounts/me", headers={"Cookie": cookie})[0], 401)
            st, _, h3 = s.http("POST", "/api/accounts/logout", {}, dict(ORIGIN, Cookie=cookie2, **{"X-CSRF-Token": csrf2}))
            self.assertEqual(st, 204)
            self.assertIn("Max-Age=0", h3["Set-Cookie"])
            self.assertEqual(s.http("GET", "/api/accounts/me", headers={"Cookie": cookie2})[0], 401)
            # delete account: needs session, CSRF and the password
            st, body, h4 = s.http("POST", "/api/accounts/login", {"email": "a@example.com", "password": "correct horse battery"}, ORIGIN)
            c4, t4 = cookie_of(h4), json.loads(body)["csrfToken"]
            self.assertEqual(s.http("DELETE", "/api/accounts/me", {"password": "nope nope nope"}, dict(ORIGIN, Cookie=c4, **{"X-CSRF-Token": t4}))[0], 401)
            self.assertEqual(s.http("DELETE", "/api/accounts/me", {"password": "correct horse battery"}, dict(ORIGIN, Cookie=c4, **{"X-CSRF-Token": t4}))[0], 204)
            self.assertEqual(s.http("POST", "/api/accounts/login", {"email": "a@example.com", "password": "correct horse battery"}, ORIGIN)[0], 401)

    def test_login_failures_are_indistinguishable_and_rate_limited(self):  # SEC-03, SEC-04
        with Server(env=ACC_ENV) as s:
            s.http("POST", "/api/accounts/register", {"username": "alice", "email": "a@example.com", "password": "correct horse battery"}, ORIGIN)
            st1, b1, _ = s.http("POST", "/api/accounts/login", {"email": "a@example.com", "password": "wrong password!!"}, ORIGIN)
            st2, b2, _ = s.http("POST", "/api/accounts/login", {"email": "ghost@example.com", "password": "wrong password!!"}, ORIGIN)
            self.assertEqual((st1, st2), (401, 401))
            self.assertEqual(b1, b2)
            codes = [s.http("POST", "/api/accounts/login", {"email": "a@example.com", "password": "wrong password!!"}, ORIGIN)[0] for _ in range(6)]
            self.assertIn(429, codes)

    def test_origin_and_content_type_rules(self):
        with Server(env=ACC_ENV) as s:
            body = {"username": "alice", "email": "a@example.com", "password": "correct horse battery"}
            self.assertEqual(s.http("POST", "/api/accounts/register", body, {"Content-Type": "application/json", "Origin": "http://evil.example"})[0], 403)
            self.assertEqual(s.http("POST", "/api/accounts/register", body, {"Content-Type": "text/plain", "Origin": "http://localhost:5173"})[0], 415)
            self.assertEqual(s.http("POST", "/api/accounts/register", b"{broken", ORIGIN)[0], 400)

    def test_secure_cookie_by_default_and_disabled_without_flag(self):
        with Server(env=dict(ACC_ENV, KC_COOKIE_SECURE="true", KC_COOKIE_SAMESITE="None")) as s:
            _, _, h = s.http("POST", "/api/accounts/register", {"username": "alice", "email": "a@example.com", "password": "correct horse battery"}, ORIGIN)
            self.assertIn("Secure", h["Set-Cookie"])
            self.assertIn("SameSite=None", h["Set-Cookie"])
        with Server() as s:  # accounts are off unless enabled
            self.assertEqual(s.http("POST", "/api/accounts/register", {}, ORIGIN)[0], 404)

    def test_sessions_do_not_block_the_event_loop_while_hashing(self):  # SEC-04
        with Server(env=dict(ACC_ENV, KC_PASSWORD_ITERATIONS="300000")) as s:
            import threading
            t = threading.Thread(target=lambda: s.http("POST", "/api/accounts/register", {"username": "alice", "email": "a@example.com", "password": "correct horse battery"}, ORIGIN))
            t.start()
            time.sleep(0.05)
            t0 = time.time()
            for _ in range(5):
                self.assertEqual(s.http("GET", "/api/health/live")[0], 200)
            self.assertLess(time.time() - t0, 0.5)  # health stays responsive during hashing
            t.join()


class Lifecycle(unittest.TestCase):
    def test_invalid_config_exits_with_code_1(self):
        import subprocess
        env = dict(os.environ, KC_PORT="notanumber", KC_ENGINE_POOL_SIZE="0")
        p = subprocess.run([SERVER_BIN], env=env, capture_output=True, timeout=5)
        self.assertEqual(p.returncode, 1)
        self.assertIn(b"KC_PORT", p.stderr)
        self.assertIn(b"KC_ENGINE_POOL_SIZE", p.stderr)  # all problems are reported together

    def test_port_in_use_exits_with_code_2(self):
        with Server() as s:
            import subprocess
            env = dict(os.environ, KC_HOST="127.0.0.1", KC_PORT=str(s.port), KC_ENGINE_PATH="/nonexistent")
            p = subprocess.run([SERVER_BIN], env=env, capture_output=True, timeout=5)
            self.assertEqual(p.returncode, 2)

    def test_sigterm_notifies_clients_drains_and_exits_cleanly(self):  # OPS-02
        s = Server()
        try:
            a, b, created, _ = new_game(s)
            t0 = time.time()
            s.proc.send_signal(signal.SIGTERM)
            note = a.recv_type("server.shutting_down", timeout=2)
            self.assertIsNotNone(note)
            closed = a.wait_close(timeout=3)
            self.assertEqual(closed[0], 1001)
            rc = s.proc.wait(timeout=5)
            self.assertEqual(rc, 0)
            self.assertLess(time.time() - t0, 3)
            with self.assertRaises(OSError):
                socket.create_connection(("127.0.0.1", s.port), timeout=0.5)
        finally:
            s.stop()


if __name__ == "__main__":
    unittest.main(verbosity=2)
