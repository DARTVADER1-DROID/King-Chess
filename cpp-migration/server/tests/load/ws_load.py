#!/usr/bin/env python3
"""Indicative load test: N concurrent games over real WebSockets against the real server binary.

Usage: ws_load.py [games=200] [plies_per_game=12]
Reports ack latency percentiles, errors and server memory/CPU. The Python client is single-threaded,
so on small machines the client is usually the bottleneck: treat the numbers as a floor, not a limit.
"""
import asyncio, base64, hashlib, json, os, struct, sys, time

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "e2e"))
from ws_client import Server  # noqa: E402

GUID = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"
CYCLE = [("g1", "f3"), ("g8", "f6"), ("f3", "g1"), ("f6", "g8")]


class Client:
    def __init__(self, port):
        self.port = port

    async def open(self):
        self.r, self.w = await asyncio.open_connection("127.0.0.1", self.port)
        key = base64.b64encode(os.urandom(16)).decode()
        self.w.write((f"GET /ws HTTP/1.1\r\nHost: x\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\nOrigin: http://localhost:5173\r\n\r\n").encode())
        head = await self.r.readuntil(b"\r\n\r\n")
        assert b" 101 " in head, head
        await self.recv("session.ready")

    def send(self, type_, payload=None, id_=None):
        m = {"v": 1, "type": type_}
        if id_: m["id"] = id_
        if payload is not None: m["payload"] = payload
        data = json.dumps(m).encode()
        mask = os.urandom(4)
        n = len(data)
        hdr = bytes([0x81, 0x80 | n]) if n < 126 else bytes([0x81, 0x80 | 126]) + struct.pack(">H", n)
        self.w.write(hdr + mask + bytes(b ^ mask[i % 4] for i, b in enumerate(data)))

    async def _frame(self):
        b0, b1 = await self.r.readexactly(2)
        n = b1 & 0x7F
        if n == 126: n = struct.unpack(">H", await self.r.readexactly(2))[0]
        elif n == 127: n = struct.unpack(">Q", await self.r.readexactly(8))[0]
        return b0 & 0x0F, await self.r.readexactly(n)

    async def recv(self, type_=None, pred=None):
        while True:
            op, payload = await self._frame()
            if op != 1: continue
            m = json.loads(payload)
            if (type_ is None or m["type"] == type_) and (pred is None or pred(m)):
                return m


async def play(port, latencies, errors, plies):
    a, b = Client(port), Client(port)
    await a.open(); await b.open()
    a.send("game.create", {"name": "A"}, "c")
    created = await a.recv("game.created")
    gid = created["payload"]["gameId"]
    b.send("game.join", {"gameId": gid, "name": "B"}, "j")
    await b.recv("game.joined")
    for ply in range(plies):
        mover, other = (a, b) if ply % 2 == 0 else (b, a)
        f, t = CYCLE[ply % 4]
        t0 = time.perf_counter()
        mover.send("game.move", {"gameId": gid, "expectedPly": ply, "from": f, "to": t}, f"m{ply}")
        m = await mover.recv(pred=lambda m: m["type"] in ("ack", "error"))
        latencies.append((time.perf_counter() - t0) * 1000)
        if m["type"] == "error":
            errors.append(m["payload"]["code"]); break
        await other.recv("game.move_applied", pred=lambda m, p=ply + 1: m["payload"]["ply"] == p)
    for c in (a, b):
        c.w.close()


def rss_mb(pid):
    for line in open(f"/proc/{pid}/status"):
        if line.startswith("VmRSS"):
            return int(line.split()[1]) / 1024


async def main():
    games = int(sys.argv[1]) if len(sys.argv) > 1 else 200
    plies = int(sys.argv[2]) if len(sys.argv) > 2 else 12
    with Server(env={"KC_MAX_CONNECTIONS": "20000", "KC_MAX_CONNECTIONS_PER_IP": "20000", "KC_MAX_OPEN_ROOMS_PER_IP": "10000",
                     "KC_MAX_ROOMS": "20000", "KC_MSG_RATE_PER_SEC": "1000", "KC_MSG_BURST": "1000"}) as s:
        base = rss_mb(s.proc.pid)
        lat, err = [], []
        t0 = time.time()
        await asyncio.gather(*[play(s.port, lat, err, plies) for _ in range(games)])
        dt = time.time() - t0
        lat.sort()
        pct = lambda p: lat[min(len(lat) - 1, int(len(lat) * p))]
        cpu = sum(float(x) for x in open(f"/proc/{s.proc.pid}/stat").read().split()[13:15]) / os.sysconf("SC_CLK_TCK")
        print(f"games={games} connections={games * 2} moves={len(lat)} errors={len(err)} wall={dt:.1f}s")
        print(f"ack latency ms: p50={pct(.5):.2f} p90={pct(.9):.2f} p99={pct(.99):.2f} max={lat[-1]:.2f}")
        print(f"server cpu={cpu:.2f}s rss={rss_mb(s.proc.pid):.1f}MB (idle baseline {base:.1f}MB)")
        assert not err, err


asyncio.run(main())
