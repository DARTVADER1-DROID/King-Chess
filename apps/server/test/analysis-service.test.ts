import test from "node:test";
import assert from "node:assert/strict";
import { AnalysisInputError, AnalysisService, AnalysisUnavailableError } from "../src/analysis/AnalysisService.js";
import type { ChessEngine } from "../src/analysis/engine/EnginePort.js";

const fakeEngine: ChessEngine = {
  async analyze(fen, depth) {
    return { bestMove: "e2e4", score: { kind: "centipawns", value: 25, perspective: "side-to-move" }, depth, nodes: 100, timeMs: 10, principalVariation: ["e2e4"], lines: [{ rank: 1, move: "e2e4", score: { kind: "centipawns", value: 25, perspective: "side-to-move" }, depth, nodes: 100, timeMs: 10, moves: ["e2e4"] }] };
  },
  async close() {}
};

test("validates FEN and depth before calling the engine", async () => {
  const service = new AnalysisService(fakeEngine);
  await assert.rejects(() => service.analyze({ fen: "invalid", depth: 10 }), AnalysisInputError);
  await assert.rejects(() => service.analyze({ fen: "8/8/8/8/8/8/8/8 w - - 0 1", depth: 10 }), AnalysisInputError);
  await assert.rejects(() => service.analyze({ fen: "8/8/8/8/8/8/8/8 w - - 0 1", depth: 99 }), AnalysisInputError);
});

test("returns a normalized engine result for a valid position", async () => {
  const service = new AnalysisService(fakeEngine);
  const result = await service.analyze({ fen: "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", depth: 10 });
  assert.equal(result.bestMove, "e2e4");
  assert.equal(result.depth, 10);
});

test("forwards a supported Elo target to Stockfish", async () => {
  let received: number | undefined;
  const engine: ChessEngine = {
    async analyze(fen, depth, multiPv, elo) {
      received = elo;
      return { bestMove: "e2e4", score: null, depth, nodes: 1, timeMs: 1, principalVariation: ["e2e4"], lines: [] };
    },
    async close() {}
  };
  const service = new AnalysisService(engine);
  await service.analyze({ fen: "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", depth: 12, elo: 1900 });
  assert.equal(received, 1900);
});

test("forwards a beginner Stockfish skill level", async () => {
  let receivedSkillLevel: number | undefined;
  const engine: ChessEngine = {
    async analyze(fen, depth, multiPv, elo, signal, moveTimeMs, skillLevel) {
      receivedSkillLevel = skillLevel;
      return { bestMove: "e2e4", score: null, depth, nodes: 1, timeMs: 1, principalVariation: ["e2e4"], lines: [] };
    },
    async close() {}
  };
  const service = new AnalysisService(engine);
  await service.analyze({ fen: START_FEN, depth: 22, multiPv: 1, skillLevel: 3, moveTimeMs: 180 });
  assert.equal(receivedSkillLevel, 3);
});

test("rejects invalid skill levels and mutually exclusive strength settings", async () => {
  const service = new AnalysisService(fakeEngine);
  for (const skillLevel of [-1, 21, 1.5, "3", null]) {
    await assert.rejects(() => service.analyze({ fen: START_FEN, skillLevel }), AnalysisInputError, String(skillLevel));
  }
  await assert.rejects(() => service.analyze({ fen: START_FEN, elo: 1500, skillLevel: 3 }), AnalysisInputError);
});

test("rejects Elo values outside Stockfish supported bounds", async () => {
  const service = new AnalysisService(fakeEngine);
  const fen = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";
  for (const elo of [0, 1319, 3191, 4000, 1500.5, "1900", null]) {
    await assert.rejects(() => service.analyze({ fen, elo }), AnalysisInputError, String(elo));
  }
});

test("defaults manual analysis to three candidate lines", async () => {
  let receivedMultiPv: number | undefined;
  const engine: ChessEngine = {
    async analyze(fen, depth, multiPv) {
      receivedMultiPv = multiPv;
      return { bestMove: "e2e4", score: null, depth, nodes: 1, timeMs: 1, principalVariation: ["e2e4"], lines: [] };
    },
    async close() {}
  };
  const service = new AnalysisService(engine);
  await service.analyze({ fen: "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1" });
  assert.equal(receivedMultiPv, 3);
});

test("forwards single-line MultiPV for AI move generation", async () => {
  let receivedMultiPv: number | undefined;
  const engine: ChessEngine = {
    async analyze(fen, depth, multiPv) {
      receivedMultiPv = multiPv;
      return { bestMove: "e2e4", score: null, depth, nodes: 1, timeMs: 1, principalVariation: ["e2e4"], lines: [] };
    },
    async close() {}
  };
  const service = new AnalysisService(engine);
  await service.analyze({ fen: "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", multiPv: 1 });
  assert.equal(receivedMultiPv, 1);
});

test("forwards a bounded move-time search request to the engine", async () => {
  let receivedMoveTime: number | undefined;
  const engine: ChessEngine = {
    async analyze(fen, depth, multiPv, elo, signal, moveTimeMs) {
      receivedMoveTime = moveTimeMs;
      return { bestMove: "e2e4", score: null, depth, nodes: 1, timeMs: moveTimeMs ?? 1, principalVariation: ["e2e4"], lines: [] };
    },
    async close() {}
  };
  const service = new AnalysisService(engine);
  await service.analyze({ fen: START_FEN, depth: 22, multiPv: 1, moveTimeMs: 350, elo: 1500 });
  assert.equal(receivedMoveTime, 350);
});

test("rejects move-time budgets outside the safe range", async () => {
  const service = new AnalysisService(fakeEngine);
  for (const moveTimeMs of [0, 99, 5001, 100.5, "350", null]) {
    await assert.rejects(() => service.analyze({ fen: START_FEN, moveTimeMs }), AnalysisInputError, String(moveTimeMs));
  }
});

test("rejects MultiPV values outside the supported range", async () => {
  const service = new AnalysisService(fakeEngine);
  const fen = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";
  for (const multiPv of [0, 6, 1.5, "1", null]) {
    await assert.rejects(() => service.analyze({ fen, multiPv }), AnalysisInputError, String(multiPv));
  }
});


const START_FEN = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";

test("serializes concurrent analysis requests through the shared engine", async () => {
  let active = 0;
  let maximumActive = 0;
  const engine: ChessEngine = {
    async analyze(fen, depth) {
      active += 1;
      maximumActive = Math.max(maximumActive, active);
      await new Promise(resolve => setTimeout(resolve, 10));
      active -= 1;
      return { bestMove: "e2e4", score: null, depth, nodes: 1, timeMs: 1, principalVariation: [], lines: [] };
    },
    async close() {}
  };
  const service = new AnalysisService(engine);
  await Promise.all(Array.from({ length: 3 }, () => service.analyze({ fen: START_FEN, depth: 5 })));
  assert.equal(maximumActive, 1);
});

test("bounds the analysis queue instead of accepting unlimited work", async () => {
  let release!: () => void;
  const gate = new Promise<void>(resolve => { release = resolve; });
  const engine: ChessEngine = {
    async analyze(fen, depth) {
      await gate;
      return { bestMove: "e2e4", score: null, depth, nodes: 1, timeMs: 1, principalVariation: [], lines: [] };
    },
    async close() {}
  };
  const service = new AnalysisService(engine);
  const accepted = Array.from({ length: 4 }, () => service.analyze({ fen: START_FEN, depth: 5 }));
  await assert.rejects(
    () => service.analyze({ fen: START_FEN, depth: 5 }),
    error => error instanceof AnalysisUnavailableError
  );
  release();
  await Promise.all(accepted);
});

test("skips an analysis request cancelled while waiting in the queue", async () => {
  let release!: () => void;
  const gate = new Promise<void>(resolve => { release = resolve; });
  let engineCalls = 0;
  const engine: ChessEngine = {
    async analyze(fen, depth) {
      engineCalls += 1;
      if (engineCalls === 1) await gate;
      return { bestMove: "e2e4", score: null, depth, nodes: 1, timeMs: 1, principalVariation: [], lines: [] };
    },
    async close() {}
  };
  const service = new AnalysisService(engine);
  const first = service.analyze({ fen: START_FEN, depth: 5 });
  const controller = new AbortController();
  const second = service.analyze({ fen: START_FEN, depth: 5 }, controller.signal);
  controller.abort();
  release();
  await first;
  await assert.rejects(second, error => error instanceof Error && error.name === "AbortError");
  assert.equal(engineCalls, 1);
});
