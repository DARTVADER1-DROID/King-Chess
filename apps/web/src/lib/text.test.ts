import { test } from "node:test";
import assert from "node:assert/strict";
import { engineErrorText, sentence } from "./text.js";

test("sentence capitalises and ends with a full stop once", () => {
  assert.equal(sentence("engine process exited"), "Engine process exited.");
  assert.equal(sentence("Already done."), "Already done.");
  assert.equal(sentence("  why?  "), "Why?");
  assert.equal(sentence(""), "");
});

test("engine errors get friendly wording, unknown ones fall back to the server message", () => {
  assert.equal(engineErrorText("ENGINE_UNAVAILABLE", "engine process exited"), "Stockfish is not responding right now.");
  assert.equal(engineErrorText("ENGINE_BUSY", "queue full"), "Stockfish is busy with other games.");
  assert.equal(engineErrorText("SOMETHING_ELSE", "odd failure"), "Odd failure.");
});
