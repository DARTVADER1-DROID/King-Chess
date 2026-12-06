// Pure reducer: server messages -> client view of the session. No React, no sockets, no chess.js.
import type { Claimable, Clocks, Color, GameStatus, MoveEntry, PlayerInfo, ServerMessage, Snapshot, TimeControlInfo } from "../protocol.generated.js";

export interface RoomView {
  gameId: string;
  mode: "online" | "engine";
  state: "waiting" | "active" | "finished" | "aborted";
  fen: string;
  turn: Color;
  status: GameStatus;
  ply: number;
  moves: MoveEntry[];
  players: { white: PlayerInfo | null; black: PlayerInfo | null };
  you: { color: Color; playerId: string } | null;
  drawOffer: Color | null;
  rematchOffer: Color | null;
  timeControl: TimeControlInfo;
  clocks: Clocks | null;
  clocksReceivedAt: number;  // performance.now() when the clocks arrived
  result: { result: string; reason: string } | null;
  claimable: Claimable;
  engine: { color: Color; elo: number | null; thinking: boolean; stalled: boolean } | null;
}

export type OpponentStatus = "connected" | "disconnected" | "left";

export interface SessionState {
  room: RoomView | null;
  seat: { gameId: string; seatToken: string } | null;  // kept in sessionStorage so a reload can resume
  opponent: OpponentStatus | null;
  engineError: { code: string; message: string; retryAfterMs?: number } | null;
  resyncNeeded: boolean;
  notice: string | null;
}

export const initialSession: SessionState = { room: null, seat: null, opponent: null, engineError: null, resyncNeeded: false, notice: null };

export function roomFromSnapshot(s: Snapshot, now: number): RoomView {
  return {
    gameId: s.gameId, mode: s.mode, state: s.state, fen: s.fen, turn: s.turn, status: s.status, ply: s.ply, moves: s.moves,
    players: s.players, you: s.you, drawOffer: s.drawOffer, rematchOffer: s.rematchOffer, timeControl: s.timeControl,
    clocks: s.clocks, clocksReceivedAt: now, result: s.result, claimable: s.claimable,
    engine: s.engine ? { color: s.engine.color, elo: s.engine.elo, thinking: s.engine.thinking, stalled: s.engine.stalled } : null
  };
}

function opponentOf(room: RoomView): OpponentStatus | null {
  if (!room.you || room.mode === "engine") return null;
  const other = room.players[room.you.color === "white" ? "black" : "white"];
  return other ? (other.connected ? "connected" : "disconnected") : null;
}

const ABORT_REASONS: Record<string, string> = {
  creator_left: "The game was cancelled.",
  waiting_timeout: "Nobody joined in time, so the game was closed.",
  abandoned: "The game was abandoned.",
  player_left: "The game ended."
};

export function applyServerMessage(state: SessionState, msg: ServerMessage, now: number): SessionState {
  switch (msg.type) {
    case "game.created":
    case "game.joined":
    case "game.rematch_started": {
      const room = roomFromSnapshot(msg.payload.snapshot, now);
      return { ...state, room, seat: { gameId: msg.payload.gameId, seatToken: msg.payload.seatToken }, opponent: opponentOf(room), engineError: null, resyncNeeded: false, notice: null };
    }
    case "game.snapshot": {
      const room = roomFromSnapshot(msg.payload, now);
      return { ...state, room, opponent: opponentOf(room), resyncNeeded: false };
    }
    case "game.move_applied": {
      const room = state.room;
      const p = msg.payload;
      if (!room || room.gameId !== p.gameId || p.ply <= room.ply) return state;     // unrelated or duplicate
      if (p.ply !== room.ply + 1) return { ...state, resyncNeeded: true };            // gap: ask for a snapshot
      return {
        ...state,
        room: {
          ...room, fen: p.fen, turn: p.turn, status: p.status, ply: p.ply, moves: [...room.moves, { ply: p.ply, uci: p.uci, san: p.san }],
          drawOffer: null, rematchOffer: null, clocks: p.clocks, clocksReceivedAt: now, claimable: p.claimable,
          engine: room.engine ? { ...room.engine, thinking: false } : null
        },
        engineError: null
      };
    }
    case "game.finished": {
      const room = state.room;
      if (!room || room.gameId !== msg.payload.gameId) return state;
      return { ...state, room: { ...room, state: "finished", drawOffer: null, result: { result: msg.payload.result, reason: msg.payload.reason }, clocks: msg.payload.clocks, clocksReceivedAt: now, claimable: { threefold: false, fiftyMove: false }, engine: room.engine ? { ...room.engine, thinking: false } : null } };
    }
    case "game.draw_state": {
      const room = state.room;
      if (!room || room.gameId !== msg.payload.gameId) return state;
      return { ...state, room: { ...room, drawOffer: msg.payload.offeredBy }, notice: msg.payload.declinedBy ? "Draw offer declined." : state.notice };
    }
    case "game.rematch_state": {
      const room = state.room;
      if (!room || room.gameId !== msg.payload.gameId) return state;
      return { ...state, room: { ...room, rematchOffer: msg.payload.offeredBy }, notice: msg.payload.declinedBy ? "Rematch declined." : state.notice };
    }
    case "game.opponent_status":
      if (!state.room || state.room.gameId !== msg.payload.gameId) return state;
      return { ...state, opponent: msg.payload.status };
    case "engine.thinking": {
      const room = state.room;
      if (!room || room.gameId !== msg.payload.gameId || !room.engine) return state;
      return { ...state, room: { ...room, engine: { ...room.engine, thinking: true, stalled: false } }, engineError: null };
    }
    case "engine.error": {
      const room = state.room;
      if (!room || room.gameId !== msg.payload.gameId) return state;
      return { ...state, room: room.engine ? { ...room, engine: { ...room.engine, thinking: false, stalled: true } } : room, engineError: { code: msg.payload.code, message: msg.payload.message, retryAfterMs: msg.payload.retryAfterMs } };
    }
    case "game.aborted":
      return { ...state, room: null, seat: null, opponent: null, engineError: null, notice: ABORT_REASONS[msg.payload.reason] ?? "The game ended." };
    case "game.left":
      return { ...state, room: null, seat: null, opponent: null, engineError: null };
    case "game.taken_over":
      return { ...state, room: null, seat: null, opponent: null, notice: "This game was opened in another window." };
    case "server.shutting_down":
      return { ...state, notice: "The server is restarting. Your game will resume when it is back." };
    default:
      return state;
  }
}

export function clearSeat(state: SessionState): SessionState {
  return { ...state, room: null, seat: null, opponent: null, engineError: null, resyncNeeded: false };
}

const REASON_TEXT: Record<string, string> = {
  checkmate: "Checkmate", stalemate: "Stalemate", insufficient: "Insufficient material", fivefold: "Fivefold repetition",
  seventyfive: "75-move rule", agreement: "Draw agreed", resignation: "Resignation", timeout: "Time out",
  abandonment: "Opponent left", claim: "Draw claimed"
};

export function describeResult(result: string, reason: string): string {
  const why = REASON_TEXT[reason] ?? reason;
  if (result === "1-0") return `${why} · White wins`;
  if (result === "0-1") return `${why} · Black wins`;
  return `${why} · Draw`;
}

export function remainingMs(room: RoomView, color: Color, nowPerf: number): number | null {
  const c = room.clocks;
  if (!c) return null;
  const base = color === "white" ? c.whiteMs : c.blackMs;
  if (c.running !== color || room.state !== "active") return base;
  return Math.max(0, base - Math.max(0, nowPerf - room.clocksReceivedAt));
}

export function formatClock(ms: number): string {
  const total = Math.ceil(ms / 1000);
  const m = Math.floor(total / 60);
  const s = total % 60;
  return ms < 20000 && ms > 0 ? `${m}:${String(s).padStart(2, "0")}` : `${m}:${String(s).padStart(2, "0")}`;
}
