import { test } from "node:test";
import assert from "node:assert/strict";
import { initialMode, modeForPage, parseHash, planTransition } from "./navigation.js";

test("parseHash falls back to ai", () => {
  assert.equal(parseHash(""), "ai");
  assert.equal(parseHash("#local"), "local");
  assert.equal(parseHash("#nonsense"), "ai");
  assert.equal(parseHash("#settings"), "settings");
});

test("CLI-09: loading on a non-play page defaults to ai mode, not local", () => {
  assert.equal(initialMode("#analysis"), "ai");
  assert.equal(initialMode("#history"), "ai");
  assert.equal(initialMode("#settings"), "ai");
  assert.equal(initialMode("#local"), "local");
  assert.equal(initialMode("#online"), "online");
});

test("non-play pages keep the current mode", () => {
  assert.equal(modeForPage("analysis", "online"), "online");
  assert.equal(modeForPage("local", "online"), "local");
});

test("CLI-03: any mode change resets the game, whatever triggered it", () => {
  const t = planTransition({ mode: "online", gameInProgress: true }, "local");
  assert.deepEqual(t, { page: "local", mode: "local", resetGame: true, needsConfirm: true });
  const same = planTransition({ mode: "ai", gameInProgress: true }, "ai");
  assert.equal(same.resetGame, false);
  const toAnalysis = planTransition({ mode: "online", gameInProgress: true }, "analysis");
  assert.equal(toAnalysis.resetGame, false);
  assert.equal(toAnalysis.mode, "online");
});

test("CLI-10: no confirmation when nothing would be lost", () => {
  const t = planTransition({ mode: "ai", gameInProgress: false }, "online");
  assert.equal(t.resetGame, true);
  assert.equal(t.needsConfirm, false);
});
