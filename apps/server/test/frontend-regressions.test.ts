import test from "node:test";
import assert from "node:assert/strict";
import { Chess } from "chess.js";
import { parseStoredAiRating } from "../../web/src/lib/aiRatings.js";
import { undoLastTurn } from "../../web/src/lib/undoGame.js";

test("AI undo removes the human move and engine reply when the engine is Black", () => {
  const game = new Chess();
  game.move("e4");
  game.move("e5");

  const result = undoLastTurn(game.pgn(), game.fen(), "ai", "b");
  assert.ok(result);
  assert.equal(result.fen, new Chess().fen());
  assert.equal(result.pgn, "");
});

test("AI undo removes the human move and engine reply when the engine is White", () => {
  const game = new Chess();
  for (const move of ["e4", "e5", "Nf3", "Nc6", "Bb5"]) game.move(move);

  const result = undoLastTurn(game.pgn(), game.fen(), "ai", "w");
  assert.ok(result);
  const expected = new Chess();
  for (const move of ["e4", "e5", "Nf3"]) expected.move(move);
  assert.equal(result.fen, expected.fen());
  assert.equal(result.pgn, expected.pgn());
});

test("local undo removes exactly one move", () => {
  const game = new Chess();
  game.move("e4");
  game.move("e5");

  const result = undoLastTurn(game.pgn(), game.fen(), "local", "b");
  assert.ok(result);
  const expected = new Chess();
  expected.move("e4");
  assert.equal(result.fen, expected.fen());
  assert.equal(result.pgn, expected.pgn());
});

test("undo returns null for a position with no move history", () => {
  const game = new Chess();
  assert.equal(undoLastTurn("", game.fen(), "ai", "w"), null);
});

test("persisted AI rating accepts only supported presets or the maximum sentinel", () => {
  assert.equal(parseStoredAiRating("1500"), 1500);
  assert.equal(parseStoredAiRating("3100"), 3100);
  assert.equal(parseStoredAiRating("max"), null);
  for (const invalid of ["0", "1319", "3191", "4000", "1500.5", "-1500", "not-a-number", ""]) {
    assert.equal(parseStoredAiRating(invalid), 1500, invalid);
  }
  assert.equal(parseStoredAiRating(null), 1500);
});

import { gameSessionReducer, INITIAL_GAME_SESSION_STATE } from "../../web/src/lib/gameSession.js";

test("game session reducer commits a position without changing session identity or result", () => {
  const game = new Chess();
  game.move("e4");
  const state = gameSessionReducer(INITIAL_GAME_SESSION_STATE, {
    type: "position-committed", fen: game.fen(), pgn: game.pgn()
  });
  assert.equal(state.fen, game.fen());
  assert.equal(state.pgn, game.pgn());
  assert.equal(state.result, null);
  assert.equal(state.generation, 0);
});

test("game session reducer records a result without changing canonical position", () => {
  const game = new Chess();
  game.move("d4");
  const position = gameSessionReducer(INITIAL_GAME_SESSION_STATE, {
    type: "position-committed", fen: game.fen(), pgn: game.pgn()
  });
  const result = gameSessionReducer(position, { type: "result-set", result: "white-resigned" });
  assert.equal(result.fen, position.fen);
  assert.equal(result.pgn, position.pgn);
  assert.equal(result.result, "white-resigned");
});

test("game session reset clears position and result while advancing generation", () => {
  const game = new Chess();
  game.move("e4");
  const changed = gameSessionReducer(INITIAL_GAME_SESSION_STATE, {
    type: "position-committed", fen: game.fen(), pgn: game.pgn()
  });
  const finished = gameSessionReducer(changed, { type: "result-set", result: "draw" });
  const reset = gameSessionReducer(finished, { type: "session-reset", generation: 1 });
  assert.equal(reset.fen, new Chess().fen());
  assert.equal(reset.pgn, "");
  assert.equal(reset.result, null);
  assert.equal(reset.generation, 1);
});

import { applySessionMove } from "../../web/src/lib/gameSession.js";

test("session owner applies a move intent without mutating the previous state", () => {
  const next = applySessionMove(INITIAL_GAME_SESSION_STATE, { from: "e2", to: "e4" });
  assert.equal(INITIAL_GAME_SESSION_STATE.pgn, "");
  const game = new Chess();
  game.move("e4");
  assert.equal(next.fen, game.fen());
  assert.equal(next.pgn, game.pgn());
});

test("session owner applies explicit promotion intents", () => {
  const game = new Chess();
  for (const move of ["a4", "h5", "a5", "h4", "a6", "h3", "axb7", "hxg2"]) game.move(move);
  const state = { ...INITIAL_GAME_SESSION_STATE, fen: game.fen(), pgn: game.pgn() };
  const promoted = applySessionMove(state, { from: "b7", to: "a8", promotion: "n" });
  const expected = new Chess();
  for (const move of ["a4", "h5", "a5", "h4", "a6", "h3", "axb7", "gxh2", "bxa8=N"]) expected.move(move);
  assert.equal(promoted.fen, expected.fen());
});

test("session owner rejects an illegal move intent without changing its input state", () => {
  assert.throws(() => applySessionMove(INITIAL_GAME_SESSION_STATE, { from: "e2", to: "e5" }));
  assert.equal(INITIAL_GAME_SESSION_STATE.pgn, "");
});
