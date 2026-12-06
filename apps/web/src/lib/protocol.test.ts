import { test } from "node:test";
import assert from "node:assert/strict";
import { decodeServerMessage, encodeMessage, websocketUrl } from "./protocol.js";
import { positionKey, samePosition } from "./fen.js";
import { readBool, local } from "./storage.js";

test("encodeMessage builds protocol v1 envelopes", () => {
  const m = JSON.parse(encodeMessage("game.move", { gameId: "g", expectedPly: 2, from: "e2", to: "e4" }, "req1"));
  assert.deepEqual(m, { v: 1, type: "game.move", id: "req1", payload: { gameId: "g", expectedPly: 2, from: "e2", to: "e4" } });
  assert.deepEqual(JSON.parse(encodeMessage("game.resign")), { v: 1, type: "game.resign" });
});

test("decodeServerMessage rejects anything that is not a v1 message", () => {
  assert.equal(decodeServerMessage("{nope"), null);
  assert.equal(decodeServerMessage("[]"), null);
  assert.equal(decodeServerMessage('{"v":2,"type":"pong","payload":{}}'), null);
  assert.equal(decodeServerMessage('{"v":1,"type":"pong"}'), null);
  assert.equal(decodeServerMessage('{"v":1,"type":"pong","payload":{}}')?.type, "pong");
});

test("websocketUrl converts http(s) to ws(s)", () => {
  assert.equal(websocketUrl("", "http://localhost:5173"), "ws://localhost:5173/ws");
  assert.equal(websocketUrl("https://api.example.com/", "https://x"), "wss://api.example.com/ws");
});

test("positions compare by placement, side and castling only", () => {
  const a = "rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq e3 0 1";
  const b = "rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq - 0 1";
  assert.ok(samePosition(a, b));
  assert.ok(!samePosition(a, a.replace(" b ", " w ")));
  assert.equal(positionKey(a), "rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq");
});

test("CLI-11: storage never throws when the browser blocks it", () => {
  // In Node there is no localStorage at all: every call must degrade quietly.
  assert.equal(local.get("x"), null);
  local.set("x", "1");
  local.remove("x");
  assert.equal(readBool(local, "flag", true), true);
});
