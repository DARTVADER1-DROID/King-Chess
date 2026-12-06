"""Dependency-free WebSocket test client and server process helper."""
import base64, json, os, select, signal, socket, struct, subprocess, time, urllib.request, urllib.error

sys_path_tools = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", "..", "tools"))
import sys
sys.path.insert(0, sys_path_tools)
from jsonschema_lite import message_validator  # noqa: E402

_SCHEMA = json.load(open(os.path.join(sys_path_tools, "..", "protocol", "messages.schema.json")))
_CHECK_SERVER = message_validator(_SCHEMA, "server")  # every server message is validated against the schema


ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
SERVER_BIN = os.environ.get("KC_SERVER_BIN", os.path.join(ROOT, "build", "king-chess-server"))
FAKE_ENGINE_BIN = os.environ.get("KC_FAKE_ENGINE_BIN", os.path.join(ROOT, "build", "fake_uci_engine"))


def free_port():
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    port = s.getsockname()[1]
    s.close()
    return port


class Server:
    def __init__(self, env=None, engine_mode="normal"):
        self.port = free_port()
        e = dict(os.environ)
        e.update({
            "KC_HOST": "127.0.0.1", "KC_PORT": str(self.port),
            "KC_ENGINE_PATH": FAKE_ENGINE_BIN,
            "KC_ENGINE_POOL_SIZE": "1", "KC_LOG_LEVEL": "warn",
            "KC_ALLOWED_ORIGINS": "http://localhost:5173",
            "KC_FAKE_MODE": engine_mode,
            "KC_GRACE_MS": "60000", "KC_SHUTDOWN_DRAIN_MS": "400",
        })
        e.update(env or {})
        self.proc = subprocess.Popen([SERVER_BIN], env=e,
                                     stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        deadline = time.time() + 5
        while time.time() < deadline:
            try:
                socket.create_connection(("127.0.0.1", self.port), timeout=0.2).close()
                break
            except OSError:
                time.sleep(0.05)
        # wait for engine readiness
        for _ in range(100):
            try:
                if self.http("GET", "/api/health/ready")[0] == 200:
                    break
            except Exception:
                pass
            time.sleep(0.05)

    def http(self, method, path, body=None, headers=None):
        req = urllib.request.Request(f"http://127.0.0.1:{self.port}{path}", method=method,
                                     data=None if body is None else (body if isinstance(body, bytes) else json.dumps(body).encode()),
                                     headers=headers or {"Content-Type": "application/json"})
        try:
            with urllib.request.urlopen(req, timeout=5) as r:
                return r.status, r.read().decode(), dict(r.headers)
        except urllib.error.HTTPError as e:
            return e.code, e.read().decode(), dict(e.headers)

    def metric(self, name):
        _, text, _ = self.http("GET", "/metrics")
        total = 0.0
        for line in text.splitlines():
            if line.startswith(name + " ") or line.startswith(name + "{"):
                total += float(line.rsplit(" ", 1)[1])
        return total

    def stop(self, sig=signal.SIGTERM):
        if self.proc.poll() is None:
            self.proc.send_signal(sig)
            try:
                self.proc.wait(timeout=5)
            except subprocess.TimeoutExpired:
                self.proc.kill()
        return self.proc.returncode

    def __enter__(self):
        return self

    def __exit__(self, *a):
        if self.proc.poll() is None:
            self.proc.kill()
            self.proc.wait()


class WS:
    def __init__(self, port, origin="http://localhost:5173", raw_headers=None, expect_ok=True):
        self.sock = socket.create_connection(("127.0.0.1", port), timeout=5)
        key = base64.b64encode(os.urandom(16)).decode()
        lines = ["GET /ws HTTP/1.1", f"Host: 127.0.0.1:{port}", "Upgrade: websocket", "Connection: Upgrade",
                 f"Sec-WebSocket-Key: {key}", "Sec-WebSocket-Version: 13"]
        if origin:
            lines.append(f"Origin: {origin}")
        lines += (raw_headers or [])
        self.sock.sendall(("\r\n".join(lines) + "\r\n\r\n").encode())
        self.buf = b""
        head = self._read_head()
        self.status = int(head.split(b" ")[1])
        self.head = head
        self.closed = None
        if expect_ok:
            assert self.status == 101, head
            import hashlib
            accept = base64.b64encode(hashlib.sha1((key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11").encode()).digest())
            assert accept in head, "bad Sec-WebSocket-Accept"
            self.ready = self.recv_type("session.ready")

    def _read_head(self):
        while b"\r\n\r\n" not in self.buf:
            d = self.sock.recv(4096)
            if not d:
                break
            self.buf += d
        head, _, rest = self.buf.partition(b"\r\n\r\n")
        self.buf = rest
        return head

    def send_frame(self, opcode, payload=b"", mask=True, fin=True, raw_first=None):
        first = (0x80 if fin else 0) | opcode
        n = len(payload)
        hdr = bytes([first])
        mbit = 0x80 if mask else 0
        if n < 126:
            hdr += bytes([mbit | n])
        elif n < 65536:
            hdr += bytes([mbit | 126]) + struct.pack(">H", n)
        else:
            hdr += bytes([mbit | 127]) + struct.pack(">Q", n)
        if mask:
            m = os.urandom(4)
            payload = bytes(b ^ m[i % 4] for i, b in enumerate(payload))
            hdr += m
        self.sock.sendall(hdr + payload)

    def send(self, type_, payload=None, id_=None):
        msg = {"v": 1, "type": type_}
        if id_:
            msg["id"] = id_
        if payload is not None:
            msg["payload"] = payload
        self.send_frame(1, json.dumps(msg).encode())

    def _frame(self, timeout):
        end = time.time() + timeout
        while True:
            if len(self.buf) >= 2:
                b0, b1 = self.buf[0], self.buf[1]
                n = b1 & 0x7F
                off = 2
                if n == 126 and len(self.buf) >= 4:
                    n = struct.unpack(">H", self.buf[2:4])[0]; off = 4
                elif n == 126:
                    n = None
                elif n == 127 and len(self.buf) >= 10:
                    n = struct.unpack(">Q", self.buf[2:10])[0]; off = 10
                elif n == 127:
                    n = None
                if n is not None and len(self.buf) >= off + n:
                    payload = self.buf[off:off + n]
                    self.buf = self.buf[off + n:]
                    return b0 & 0x0F, payload
            left = end - time.time()
            if left <= 0:
                return None
            r, _, _ = select.select([self.sock], [], [], left)
            if not r:
                return None
            d = self.sock.recv(65536)
            if not d:
                return "EOF", b""
            self.buf += d

    def recv(self, timeout=3):
        """Next JSON message, or None on timeout. Close frames set self.closed."""
        while True:
            f = self._frame(timeout)
            if f is None:
                return None
            op, payload = f
            if op == "EOF":
                if self.closed is None:
                    self.closed = (None, "eof")
                return None
            if op == 1:
                msg = json.loads(payload)
                errs = _CHECK_SERVER(msg)
                if errs:
                    raise AssertionError(f"server message violates protocol schema: {errs[:3]} in {json.dumps(msg)[:300]}")
                return msg
            if op == 9:
                self.send_frame(10, payload)
            elif op == 8:
                code = struct.unpack(">H", payload[:2])[0] if len(payload) >= 2 else None
                self.closed = (code, payload[2:].decode(errors="replace"))
                return None

    def recv_type(self, type_, timeout=3):
        end = time.time() + timeout
        while time.time() < end:
            m = self.recv(max(0.05, end - time.time()))
            if m is None:
                if self.closed:
                    return None
                continue
            if m["type"] == type_:
                return m
        return None

    def recv_where(self, type_, predicate, timeout=3):
        """The first message of `type_` whose payload satisfies `predicate` (earlier ones are skipped)."""
        end = time.time() + timeout
        while time.time() < end:
            m = self.recv_type(type_, max(0.05, end - time.time()))
            if m is None:
                return None
            if predicate(m["payload"]):
                return m
        return None

    def recv_move(self, ply, timeout=3):
        """The game.move_applied for a given ply (a player also receives the echo of its own moves)."""
        end = time.time() + timeout
        while time.time() < end:
            m = self.recv_type("game.move_applied", max(0.05, end - time.time()))
            if m is None:
                return None
            if m["payload"]["ply"] == ply:
                return m
        return None

    def drain(self, timeout=0.2):
        out = []
        while True:
            m = self.recv(timeout)
            if m is None:
                return out
            out.append(m)

    def wait_close(self, timeout=3):
        end = time.time() + timeout
        while time.time() < end and self.closed is None:
            self.recv(0.2)
        return self.closed

    def close(self):
        try:
            self.sock.close()
        except OSError:
            pass
