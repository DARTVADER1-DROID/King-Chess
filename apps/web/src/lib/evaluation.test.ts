import { test } from "node:test";
import assert from "node:assert/strict";
import { describeScore, evaluationBar, formatScore, toWhite, whitePercent } from "./evaluation.js";

test("CLI-08: scores are converted to White's perspective", () => {
  assert.equal(toWhite({ kind: "cp", value: 50 }, "white").value, 50);
  assert.equal(toWhite({ kind: "cp", value: 50 }, "black").value, -50);
  assert.equal(formatScore({ kind: "cp", value: 50 }, "white"), "+0.50");
  assert.equal(formatScore({ kind: "cp", value: 50 }, "black"), "−0.50");   // good for Black to move = bad for White
  assert.equal(formatScore({ kind: "cp", value: 0 }, "white"), "0.00");
  assert.equal(formatScore({ kind: "mate", value: 3 }, "white"), "M3");
  assert.equal(formatScore({ kind: "mate", value: 3 }, "black"), "−M3");
  assert.equal(formatScore(null, "white"), "—");
});

test("the evaluation bar is logistic, symmetric and saturates", () => {
  assert.equal(whitePercent(null, "white"), 50);
  assert.equal(Math.round(whitePercent({ kind: "cp", value: 0 }, "white")), 50);
  const plus = whitePercent({ kind: "cp", value: 200 }, "white");
  const minus = whitePercent({ kind: "cp", value: -200 }, "white");
  assert.ok(Math.abs(plus + minus - 100) < 1e-9);
  assert.ok(plus > 75 && plus < 80);                       // +2 pawns is clearly better, not a wall
  assert.ok(whitePercent({ kind: "cp", value: 5000 }, "white") < 100.0001);
  assert.equal(whitePercent({ kind: "mate", value: 2 }, "white"), 100);
  assert.equal(whitePercent({ kind: "mate", value: 2 }, "black"), 0);
  assert.equal(evaluationBar({ kind: "cp", value: 100 }, "black").label, "−1.00");
});

test("describeScore names the side", () => {
  assert.equal(describeScore({ kind: "mate", value: 2 }, "black"), "Black mates in 2");
  assert.equal(describeScore({ kind: "cp", value: 35 }, "white"), "+0.35 pawns");
  assert.equal(describeScore(undefined, "white"), "Evaluation unavailable");
});
