import { test } from "node:test";
import assert from "node:assert/strict";
import { applyServerMessage, describeResult, formatClock, initialSession, remainingMs, roomFromSnapshot, type SessionState } from "./gameState.js";
import type { ServerMessage, Snapshot } from "../protocol.generated.js";

const START = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";

function snapshot(overrides: Partial<Snapshot> = {}): Snapshot {
  return {
    gameId: "g1", mode: "online", state: "active", fen: START, turn: "white", status: "active", ply: 0, moves: [],
    players: { white: { name: "A", connected: true, isEngine: false }, black: { name: "B", connected: true, isEngine: false } },
    you: { color: "white", playerId: "p1" }, drawOffer: null, rematchOffer: null, timeControl: { baseMs: 0, incrementMs: 0 },
    clocks: null, result: null, claimable: { threefold: false, fiftyMove: false }, engine: null, ...overrides
  };
}
const created = (s: Snapshot): ServerMessage => ({ v: 1, type: "game.created", payload: { gameId: s.gameId, seatToken: "tok", snapshot: s } });
const move = (ply: number, san = "e4"): ServerMessage => ({
  v: 1, type: "game.move_applied",
  payload: { gameId: "g1", ply, uci: "e2e4", san, by: "player", fen: "f" + ply, turn: ply % 2 ? "black" : "white", status: "active", clocks: null, drawOffer: null, claimable: { threefold: false, fiftyMove: false } }
});

function run(msgs: ServerMessage[], start: SessionState = initialSession): SessionState {
  return msgs.reduce((s, m, i) => applyServerMessage(s, m, 1000 + i), start);
}

test("created stores the room and the seat for resume", () => {
  const s = run([created(snapshot())]);
  assert.equal(s.room?.gameId, "g1");
  assert.deepEqual(s.seat, { gameId: "g1", seatToken: "tok" });
  assert.equal(s.opponent, "connected");
});

test("GAME-08: move deltas extend the move list in order and ignore duplicates", () => {
  let s = run([created(snapshot()), move(1), move(2, "e5")]);
  assert.equal(s.room?.ply, 2);
  assert.deepEqual(s.room?.moves.map(m => m.san), ["e4", "e5"]);
  s = applyServerMessage(s, move(2, "e5"), 2000);   // the echo of a move we already have
  assert.equal(s.room?.moves.length, 2);
  assert.equal(s.resyncNeeded, false);
});

test("a gap in plies asks for a snapshot instead of corrupting the board", () => {
  const s = run([created(snapshot()), move(3)]);
  assert.equal(s.resyncNeeded, true);
  assert.equal(s.room?.ply, 0);
  const fixed = applyServerMessage(s, { v: 1, type: "game.snapshot", payload: snapshot({ ply: 3 }) }, 3000);
  assert.equal(fixed.resyncNeeded, false);
  assert.equal(fixed.room?.ply, 3);
});

test("GAME-03: a finished game stays on screen with its result", () => {
  const s = run([created(snapshot()), { v: 1, type: "game.finished", payload: { gameId: "g1", result: "0-1", reason: "checkmate", clocks: null } },
    { v: 1, type: "game.opponent_status", payload: { gameId: "g1", color: "white", status: "left" } }]);
  assert.equal(s.room?.state, "finished");
  assert.deepEqual(s.room?.result, { result: "0-1", reason: "checkmate" });
  assert.equal(s.opponent, "left");
  assert.equal(describeResult("0-1", "checkmate"), "Checkmate. Black wins.");
  assert.equal(describeResult("1/2-1/2", "agreement"), "Draw agreed. The game is drawn.");
});

test("draw and rematch state follow the server", () => {
  let s = run([created(snapshot()), { v: 1, type: "game.draw_state", payload: { gameId: "g1", offeredBy: "black" } }]);
  assert.equal(s.room?.drawOffer, "black");
  s = applyServerMessage(s, { v: 1, type: "game.draw_state", payload: { gameId: "g1", offeredBy: null, declinedBy: "white" } }, 5);
  assert.equal(s.room?.drawOffer, null);
  assert.equal(s.notice, "Draw offer declined.");
  s = applyServerMessage(s, move(1), 6);
  assert.equal(s.room?.drawOffer, null);
});

test("aborted, left and taken-over clear the room and the seat", () => {
  for (const type of ["game.left", "game.taken_over"] as const) {
    const s = run([created(snapshot()), { v: 1, type, payload: {} } as ServerMessage]);
    assert.equal(s.room, null);
    assert.equal(s.seat, null);
  }
  const a = run([created(snapshot()), { v: 1, type: "game.aborted", payload: { gameId: "g1", reason: "waiting_timeout" } }]);
  assert.equal(a.room, null);
  assert.ok(a.notice?.includes("Nobody joined"));
});

test("messages for another game are ignored", () => {
  const before = run([created(snapshot())]);
  const after = applyServerMessage(before, { ...move(1), payload: { ...(move(1).payload as object), gameId: "other" } } as ServerMessage, 1);
  assert.equal(after, before);
});

test("engine room: thinking and errors are tracked", () => {
  const eng = snapshot({ mode: "engine", engine: { color: "black", elo: 1500, thinking: false, stalled: false }, players: { white: { name: "Me", connected: true, isEngine: false }, black: { name: "Stockfish", connected: true, isEngine: true } } });
  let s = run([created(eng), { v: 1, type: "engine.thinking", payload: { gameId: "g1" } }]);
  assert.equal(s.room?.engine?.thinking, true);
  s = applyServerMessage(s, { v: 1, type: "engine.error", payload: { gameId: "g1", code: "ENGINE_UNAVAILABLE", message: "down", retryAfterMs: 2000 } }, 9);
  assert.equal(s.room?.engine?.stalled, true);
  assert.equal(s.engineError?.code, "ENGINE_UNAVAILABLE");
  assert.equal(s.opponent, null);                      // no "opponent connected" status for the engine
  s = applyServerMessage(s, move(1), 10);
  assert.equal(s.engineError, null);
});

test("GAME-06: clocks tick locally between server updates", () => {
  const timed = snapshot({ timeControl: { baseMs: 60000, incrementMs: 0 }, clocks: { whiteMs: 60000, blackMs: 55000, running: "black", serverTimeMs: 1 } });
  const room = roomFromSnapshot(timed, 1000);
  assert.equal(remainingMs(room, "white", 5000), 60000);          // not running: frozen
  assert.equal(remainingMs(room, "black", 3000), 53000);          // running: counts down from receipt
  assert.equal(remainingMs(room, "black", 999999), 0);
  assert.equal(remainingMs({ ...room, clocks: null }, "white", 1), null);
  assert.equal(formatClock(61000), "1:01");
  assert.equal(formatClock(0), "0:00");
});
