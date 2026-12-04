import test from "node:test";
import assert from "node:assert/strict";
import { buildUciSearchCommand, buildUciStrengthCommands, parseUciInfo } from "../src/infrastructure/engine/UciStockfishEngine.js";

test("parses centipawn search information and principal variation", () => {
  assert.deepEqual(parseUciInfo("info depth 18 seldepth 25 score cp 34 nodes 123456 time 987 pv e2e4 e7e5 g1f3"), {
    depth: 18, nodes: 123456, timeMs: 987,
    score: { kind: "centipawns", value: 34, perspective: "side-to-move" },
    principalVariation: ["e2e4", "e7e5", "g1f3"]
  });
});

test("parses mate scores and ignores unrelated UCI output", () => {
  assert.deepEqual(parseUciInfo("info depth 12 score mate -3 pv e1e2"), {
    depth: 12, score: { kind: "mate", value: -3, perspective: "side-to-move" },
    principalVariation: ["e1e2"]
  });
  assert.equal(parseUciInfo("readyok"), null);
});

test("parses MultiPV rank and its independent candidate line", () => {
  assert.deepEqual(parseUciInfo("info depth 20 multipv 2 score cp -12 nodes 800 time 30 pv d2d4 d7d5"), {
    multipv: 2, depth: 20, nodes: 800, timeMs: 30,
    score: { kind: "centipawns", value: -12, perspective: "side-to-move" },
    principalVariation: ["d2d4", "d7d5"]
  });
});

test("uses a bounded movetime command for AI turns and preserves depth searches for analysis", () => {
  assert.equal(buildUciSearchCommand(22, 350), "go movetime 350");
  assert.equal(buildUciSearchCommand(15), "go depth 15");
});

test("builds Stockfish Elo-limited UCI commands for a selected rating", () => {
  assert.deepEqual(buildUciStrengthCommands(1900), [
    "setoption name Skill Level value 20",
    "setoption name UCI_LimitStrength value true",
    "setoption name UCI_Elo value 1900"
  ]);
});

test("disables Elo limiting and applies Skill Level for beginner opponents", () => {
  assert.deepEqual(buildUciStrengthCommands(undefined, 3), [
    "setoption name UCI_LimitStrength value false",
    "setoption name Skill Level value 3"
  ]);
});

test("disables Elo limiting for unrestricted maximum strength", () => {
  assert.deepEqual(buildUciStrengthCommands(), [
    "setoption name Skill Level value 20",
    "setoption name UCI_LimitStrength value false"
  ]);
});
