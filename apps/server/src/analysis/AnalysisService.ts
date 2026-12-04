import { Chess } from "chess.js";
import type { AnalysisRequest, AnalysisResponse } from "@king-chess/shared";
import type { ChessEngine } from "./engine/EnginePort.js";

export class AnalysisInputError extends Error {}
export class AnalysisUnavailableError extends Error {}

const MIN_DEPTH = 1;
const MAX_DEPTH = 22;
const MAX_FEN_LENGTH = 128;
const MIN_ELO = 1320;
const MAX_ELO = 3190;
const MIN_SKILL_LEVEL = 0;
const MAX_SKILL_LEVEL = 20;
const DEFAULT_MULTIPV = 3;
const MIN_MULTIPV = 1;
const MAX_MULTIPV = 5;
const MAX_PENDING_ANALYSES = 4;
const MIN_MOVE_TIME_MS = 100;
const MAX_MOVE_TIME_MS = 5000;

function createAbortError(): Error {
  const error = new Error("Analysis request was cancelled.");
  error.name = "AbortError";
  return error;
}

export class AnalysisService {
  private queueTail: Promise<void> = Promise.resolve();
  private pendingAnalyses = 0;

  constructor(private readonly engine: ChessEngine) {}

  private enqueue<T>(operation: () => Promise<T>, signal?: AbortSignal): Promise<T> {
    if (this.pendingAnalyses >= MAX_PENDING_ANALYSES) {
      throw new AnalysisUnavailableError("Analysis capacity is full. Retry shortly.");
    }
    this.pendingAnalyses += 1;
    const execution = this.queueTail.then(() => {
      if (signal?.aborted) throw createAbortError();
      return operation();
    });
    this.queueTail = execution.then(() => undefined, () => undefined);
    return execution.finally(() => { this.pendingAnalyses -= 1; });
  }

  async analyze(input: unknown, signal?: AbortSignal): Promise<AnalysisResponse> {
    if (typeof input !== "object" || input === null || Array.isArray(input)) {
      throw new AnalysisInputError("Request body must be an object.");
    }
    const body = input as Partial<AnalysisRequest>;
    if (typeof body.fen !== "string" || body.fen.length > MAX_FEN_LENGTH) {
      throw new AnalysisInputError("A valid FEN string is required.");
    }
    const depth = body.depth ?? 15;
    const elo = body.elo;
    const skillLevel = body.skillLevel;
    const multiPv = body.multiPv === undefined ? DEFAULT_MULTIPV : body.multiPv;
    const moveTimeMs = body.moveTimeMs;
    if (!Number.isInteger(depth) || depth < MIN_DEPTH || depth > MAX_DEPTH) {
      throw new AnalysisInputError("Depth must be an integer between 1 and 22.");
    }
    if (elo !== undefined && (!Number.isInteger(elo) || elo < MIN_ELO || elo > MAX_ELO)) {
      throw new AnalysisInputError("Elo must be an integer between 1320 and 3190.");
    }
    if (skillLevel !== undefined && (!Number.isInteger(skillLevel) || skillLevel < MIN_SKILL_LEVEL || skillLevel > MAX_SKILL_LEVEL)) {
      throw new AnalysisInputError("Skill level must be an integer between 0 and 20.");
    }
    if (elo !== undefined && skillLevel !== undefined) {
      throw new AnalysisInputError("Choose either an Elo target or a Stockfish skill level, not both.");
    }
    if (!Number.isInteger(multiPv) || multiPv < MIN_MULTIPV || multiPv > MAX_MULTIPV) {
      throw new AnalysisInputError("MultiPV must be an integer between 1 and 5.");
    }
    if (moveTimeMs !== undefined && (!Number.isInteger(moveTimeMs) || moveTimeMs < MIN_MOVE_TIME_MS || moveTimeMs > MAX_MOVE_TIME_MS)) {
      throw new AnalysisInputError("Move time must be an integer between 100 and 5000 milliseconds.");
    }

    let chess: Chess;
    try { chess = new Chess(body.fen); }
    catch { throw new AnalysisInputError("The supplied FEN is invalid."); }
    const fen = chess.fen();
    if (chess.isGameOver()) throw new AnalysisInputError("This position is already terminal.");

    try {
      const result = await this.enqueue(() =>
        this.engine.analyze(fen, depth, multiPv, elo, signal, moveTimeMs, skillLevel), signal);
      return { fen, ...result };
    } catch (error) {
      if (signal?.aborted || (error instanceof Error && error.name === "AbortError")) throw error;
      if (error instanceof AnalysisUnavailableError) throw error;
      throw new AnalysisUnavailableError(error instanceof Error ? error.message : "Analysis engine unavailable.");
    }
  }
}
