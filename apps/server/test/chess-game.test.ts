import test from "node:test";
import assert from "node:assert/strict";
import { ChessGame } from "../src/domain/chess/ChessGame.js";

test("starts in the standard position and exposes 20 legal moves", () => {
  const game = new ChessGame();
  assert.equal(game.getTurn(), "w");
  assert.equal(game.getLegalMoves().length, 20);
  assert.equal(game.getPieces().length, 32);
});

test("applies and undoes moves without losing position state", () => {
  const game = new ChessGame();
  game.makeMove({ from: "e2", to: "e4" });
  assert.equal(game.getTurn(), "b");
  assert.match(game.getFen(), / b KQkq - 0 1$/);
  assert.equal(game.getMoveHistory()[0], "e4");
  game.undoMove();
  assert.equal(game.getTurn(), "w");
  assert.equal(game.getLegalMoves().length, 20);
});

test("rejects illegal moves and invalid FEN without corrupting state", () => {
  const game = new ChessGame();
  const initial = game.getFen();
  assert.throws(() => game.makeMove({ from: "e2", to: "e5" }));
  assert.equal(game.getFen(), initial);
  assert.throws(() => game.loadFen("not a fen"));
  assert.equal(game.getFen(), initial);
});

test("reports checkmate after the two-rook ladder", () => {
  const game = new ChessGame();
  for (const [from, to] of [["f2","f3"],["e7","e5"],["g2","g4"],["d8","h4"]] as const) {
    game.makeMove({ from, to });
  }
  assert.equal(game.getStatus(), "checkmate");
  assert.equal(game.isGameOver(), true);
});


test("supports all four white and black promotion choices and restores the pawn on undo", () => {
  const whitePromotions = ["q", "r", "b", "n"] as const;
  for (const promotion of whitePromotions) {
    const game = new ChessGame("7k/P7/8/8/8/8/8/7K w - - 0 1");
    const move = game.makeMove({ from: "a7", to: "a8", promotion });
    assert.equal(move.promotion, promotion);
    assert.equal(game.getPieceAt("a8")?.type, promotion);
    assert.equal(game.getPieceAt("a8")?.color, "w");
    assert.equal(game.getPgn().includes(`a8=${promotion.toUpperCase()}`), true);
    game.undoMove();
    assert.deepEqual(game.getPieceAt("a7"), { type: "p", color: "w" });
    assert.equal(game.getPieceAt("a8"), null);
  }

  for (const promotion of whitePromotions) {
    const game = new ChessGame("7k/8/8/8/8/8/p7/7K b - - 0 1");
    const move = game.makeMove({ from: "a2", to: "a1", promotion });
    assert.equal(move.promotion, promotion);
    assert.equal(game.getPieceAt("a1")?.type, promotion);
    assert.equal(game.getPieceAt("a1")?.color, "b");
    game.undoMove();
    assert.deepEqual(game.getPieceAt("a2"), { type: "p", color: "b" });
    assert.equal(game.getPieceAt("a1"), null);
  }
});

test("supports capture-promotion and records the captured piece", () => {
  const game = new ChessGame("r6k/1P6/8/8/8/8/8/7K w - - 0 1");
  const move = game.makeMove({ from: "b7", to: "a8", promotion: "n" });
  assert.equal(move.captured, "r");
  assert.equal(move.promotion, "n");
  assert.deepEqual(game.getPieceAt("a8"), { type: "n", color: "w" });
  assert.match(game.getPgn(), /bxa8=N/);
});
