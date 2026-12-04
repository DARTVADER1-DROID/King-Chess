import { performance } from "node:perf_hooks";
import { UciStockfishEngine } from "../src/infrastructure/engine/UciStockfishEngine.js";

const DEPTH = Number(process.env.BENCH_DEPTH ?? 12);
const REPEATS = Number(process.env.BENCH_REPEATS ?? 3);
const POSITIONS = [
  {
    name: "Opening",
    fen: "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1"
  },
  {
    name: "Middlegame",
    fen: "r1bq1rk1/ppp2ppp/2np1n2/2b1p3/2B1P3/2NP1N2/PPP2PPP/R1BQ1RK1 w - - 0 8"
  },
  {
    name: "Endgame",
    fen: "8/5pk1/6p1/3p4/3P4/5PK1/8/8 w - - 0 40"
  }
];

type Sample = { wallMs: number; engineMs: number | null; nodes: number | null };
const engine = new UciStockfishEngine();
const samples = new Map<number, Sample[]>([[1, []], [3, []]]);
const median = (values: number[]) => {
  const sorted = [...values].sort((a, b) => a - b);
  const middle = Math.floor(sorted.length / 2);
  return sorted.length % 2 ? sorted[middle] : (sorted[middle - 1] + sorted[middle]) / 2;
};

try {
  if (!Number.isInteger(DEPTH) || DEPTH < 1 || DEPTH > 22) throw new Error("BENCH_DEPTH must be an integer from 1 to 22.");
  if (!Number.isInteger(REPEATS) || REPEATS < 1 || REPEATS > 20) throw new Error("BENCH_REPEATS must be an integer from 1 to 20.");

  for (const position of POSITIONS) {
    // Warm both profiles once so process startup and first-search initialization
    // do not skew the measured samples.
    await engine.analyze(position.fen, DEPTH, 1);
    await engine.analyze(position.fen, DEPTH, 3);

    for (let repeat = 0; repeat < REPEATS; repeat += 1) {
      const order = repeat % 2 === 0 ? [1, 3] : [3, 1];
      for (const multiPv of order) {
        const started = performance.now();
        const result = await engine.analyze(position.fen, DEPTH, multiPv);
        const wallMs = performance.now() - started;
        if (!result.bestMove) throw new Error(`No best move returned for ${position.name} (MultiPV ${multiPv}).`);
        samples.get(multiPv)!.push({
          wallMs,
          engineMs: result.timeMs,
          nodes: result.nodes
        });
      }
    }
  }

  const summarize = (multiPv: number) => {
    const rows = samples.get(multiPv)!;
    return {
      medianWallMs: median(rows.map(row => row.wallMs)),
      medianEngineMs: median(rows.flatMap(row => row.engineMs === null ? [] : [row.engineMs])),
      medianNodes: median(rows.flatMap(row => row.nodes === null ? [] : [row.nodes])),
      samples: rows.length
    };
  };
  const one = summarize(1);
  const three = summarize(3);
  const wallReduction = (1 - one.medianWallMs / three.medianWallMs) * 100;
  const engineReduction = three.medianEngineMs > 0
    ? (1 - one.medianEngineMs / three.medianEngineMs) * 100
    : null;
  const nodeReduction = three.medianNodes > 0
    ? (1 - one.medianNodes / three.medianNodes) * 100
    : null;

  console.log(`## Stockfish MultiPV benchmark (depth ${DEPTH})`);
  console.log("");
  console.log(`Positions: ${POSITIONS.length}; measured samples per profile: ${one.samples}; repeats per position: ${REPEATS}. Warm-up: one search per profile and position.`);
  console.log("");
  console.log("| Profile | Median wall time | Median engine time | Median nodes |");
  console.log("|---|---:|---:|---:|");
  console.log(`| MultiPV 1 (AI) | ${one.medianWallMs.toFixed(1)} ms | ${one.medianEngineMs.toFixed(1)} ms | ${Math.round(one.medianNodes).toLocaleString()} |`);
  console.log(`| MultiPV 3 (analysis) | ${three.medianWallMs.toFixed(1)} ms | ${three.medianEngineMs.toFixed(1)} ms | ${Math.round(three.medianNodes).toLocaleString()} |`);
  console.log("");
  console.log(`- Median wall-time reduction: **${wallReduction.toFixed(1)}%**`);
  if (engineReduction !== null) console.log(`- Median Stockfish-reported search-time reduction: **${engineReduction.toFixed(1)}%**`);
  if (nodeReduction !== null) console.log(`- Median node-count reduction: **${nodeReduction.toFixed(1)}%**`);
  console.log("- This is a same-run A/B comparison, not a cross-machine benchmark. MultiPV 1 and 3 are both searched at the same depth and strength settings.");
} finally {
  await engine.close();
}
