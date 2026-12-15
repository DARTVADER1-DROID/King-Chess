import { test } from "node:test";
import assert from "node:assert/strict";
import { boardLabels } from "./labels.js";

const engineRoomPlayers = (humanColor: "white" | "black") => ({
  white: humanColor === "white" ? { name: "Me", connected: true, isEngine: false } : { name: "Stockfish", connected: true, isEngine: true },
  black: humanColor === "black" ? { name: "Me", connected: true, isEngine: false } : { name: "Stockfish", connected: true, isEngine: true }
});

test("CLI-02: playing White vs the engine puts Stockfish on the Black (top) edge", () => {
  const l = boardLabels({ mode: "ai", flipped: false, you: "white", players: engineRoomPlayers("white"), waitingForOpponent: false });
  assert.equal(l.top.color, "black");
  assert.equal(l.top.name, "Stockfish");
  assert.equal(l.top.detail, "Playing Black");
  assert.equal(l.bottom.name, "You");
  assert.equal(l.bottom.detail, "Playing White");
});

test("CLI-02: the labels follow the board when it is flipped", () => {
  const l = boardLabels({ mode: "ai", flipped: true, you: "black", players: engineRoomPlayers("black"), waitingForOpponent: false });
  assert.equal(l.top.color, "white");
  assert.equal(l.top.name, "Stockfish");
  assert.equal(l.bottom.color, "black");
  assert.equal(l.bottom.name, "You");
  assert.equal(l.bottom.detail, "Playing Black");
});

test("before the engine room exists the labels still use the chosen side", () => {
  const l = boardLabels({ mode: "ai", flipped: false, you: "white", players: null, waitingForOpponent: false });
  assert.equal(l.top.name, "Stockfish");
  assert.equal(l.bottom.name, "You");
});

test("online rooms show player names and mark you", () => {
  const players = { white: { name: "Alice", connected: true, isEngine: false }, black: { name: "Bob", connected: false, isEngine: false } };
  const l = boardLabels({ mode: "online", flipped: false, you: "white", players, waitingForOpponent: false });
  assert.equal(l.top.name, "Bob");
  assert.equal(l.bottom.name, "Alice");
  assert.equal(l.bottom.detail, "You, playing white");
  const waiting = boardLabels({ mode: "online", flipped: false, you: "white", players: { white: players.white, black: null }, waitingForOpponent: true });
  assert.equal(waiting.top.detail, "Waiting for a player");
});

test("local mode labels both sides plainly", () => {
  const l = boardLabels({ mode: "local", flipped: true, you: null, players: null, waitingForOpponent: false });
  assert.equal(l.top.name, "White");
  assert.equal(l.bottom.name, "Black");
  assert.equal(l.top.detail, "Same device");
});
