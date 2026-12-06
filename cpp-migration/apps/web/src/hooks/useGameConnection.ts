// One WebSocket to the King Chess server: reconnects forever with backoff (CLI-06), resumes the seat
// after a drop or a page reload (GAME-01), applies server deltas through the pure reducer.
import { useCallback, useEffect, useReducer, useRef, useState } from "react";
import type { AnalysisResult, ClientMessage, ServerMessage } from "../protocol.generated.js";
import { API_BASE_URL } from "../lib/api.js";
import { applyServerMessage, clearSeat, initialSession, type SessionState } from "../lib/gameState.js";
import { decodeServerMessage, encodeMessage, websocketUrl, type ClientPayload } from "../lib/protocol.js";
import { session as seatStore } from "../lib/storage.js";

const SEAT_KEY = "king-chess.seat";
const RESUME_ID = "resume";

type Action =
  | { type: "server"; msg: ServerMessage; now: number }
  | { type: "restoreSeat"; seat: { gameId: string; seatToken: string } }
  | { type: "clearSeat" }
  | { type: "notice"; text: string | null };

function reducer(state: SessionState, action: Action): SessionState {
  switch (action.type) {
    case "server": return applyServerMessage(state, action.msg, action.now);
    case "restoreSeat": return { ...state, seat: action.seat };
    case "clearSeat": return clearSeat(state);
    case "notice": return { ...state, notice: action.text };
  }
}

export type ConnectionStatus = "connecting" | "open" | "closed";
export interface ConnectionError { code: string; message: string; retryAfterMs?: number; at: number }

export interface CreateOptions {
  name: string;
  mode: "online" | "engine";
  color?: "white" | "black" | "random";
  timeControl?: { baseSeconds: number; incrementSeconds: number };
  elo?: number | null;
}

export interface GameConnection {
  status: ConnectionStatus;
  engineAvailable: boolean | null;
  session: SessionState;
  lastError: ConnectionError | null;
  createGame(opts: CreateOptions): void;
  joinGame(gameId: string, name: string): void;
  move(from: string, to: string, promotion?: "q" | "r" | "b" | "n"): void;
  resign(): void;
  offerDraw(): void;
  respondDraw(accept: boolean): void;
  claimDraw(): void;
  offerRematch(): void;
  respondRematch(accept: boolean): void;
  takeback(): void;
  engineRetry(): void;
  leave(): void;
  analyze(fen: string, depth: number, multiPv?: number): Promise<AnalysisResult>;
  cancelAnalysis(): void;
  dismissError(): void;
  dismissNotice(): void;
}

interface Pending { resolve: (r: AnalysisResult) => void; reject: (e: Error) => void }

function readStoredSeat(): { gameId: string; seatToken: string } | null {
  const raw = seatStore.get(SEAT_KEY);
  if (!raw) return null;
  try {
    const v = JSON.parse(raw) as { gameId?: unknown; seatToken?: unknown };
    return typeof v.gameId === "string" && typeof v.seatToken === "string" ? { gameId: v.gameId, seatToken: v.seatToken } : null;
  } catch {
    return null;
  }
}

export function useGameConnection(): GameConnection {
  const [session, dispatch] = useReducer(reducer, initialSession);
  const [status, setStatus] = useState<ConnectionStatus>("connecting");
  const [engineAvailable, setEngineAvailable] = useState<boolean | null>(null);
  const [lastError, setLastError] = useState<ConnectionError | null>(null);

  const socketRef = useRef<WebSocket | null>(null);
  const sessionRef = useRef(session);
  const pending = useRef(new Map<string, Pending>());
  const counter = useRef(0);
  sessionRef.current = session;

  const sendRaw = useCallback((text: string): boolean => {
    const ws = socketRef.current;
    if (!ws || ws.readyState !== WebSocket.OPEN) return false;
    ws.send(text);
    return true;
  }, []);

  const send = useCallback(<T extends ClientMessage["type"]>(type: T, payload?: ClientPayload<T>): boolean => {
    const ok = sendRaw(encodeMessage(type, payload, `c${++counter.current}`));
    if (!ok) setLastError({ code: "OFFLINE", message: "Not connected to the server. Reconnecting…", at: Date.now() });
    return ok;
  }, [sendRaw]);

  const resume = useCallback(() => {
    const seat = sessionRef.current.seat;
    if (!seat) return;
    sendRaw(encodeMessage("game.resume", { gameId: seat.gameId, seatToken: seat.seatToken, lastSeenPly: sessionRef.current.room?.ply ?? 0 }, RESUME_ID));
  }, [sendRaw]);

  // restore the seat saved by a previous page load
  useEffect(() => {
    const seat = readStoredSeat();
    if (seat) dispatch({ type: "restoreSeat", seat });
  }, []);

  // persist the seat so a reload can resume the game
  useEffect(() => {
    if (session.seat) seatStore.set(SEAT_KEY, JSON.stringify(session.seat));
    else seatStore.remove(SEAT_KEY);
  }, [session.seat]);

  // a gap in move numbers means we missed something: ask for a fresh snapshot
  useEffect(() => {
    if (session.resyncNeeded && status === "open") resume();
  }, [session.resyncNeeded, status, resume]);

  useEffect(() => {
    let disposed = false;
    let attempt = 0;
    let timer: ReturnType<typeof setTimeout> | undefined;

    const failPending = (why: string) => {
      for (const p of pending.current.values()) p.reject(new Error(why));
      pending.current.clear();
    };

    const connect = () => {
      if (disposed) return;
      setStatus("connecting");
      const ws = new WebSocket(websocketUrl(API_BASE_URL, window.location.origin));
      socketRef.current = ws;

      ws.onopen = () => { attempt = 0; setStatus("open"); };

      ws.onmessage = event => {
        if (typeof event.data !== "string") return;
        const msg = decodeServerMessage(event.data);
        if (!msg) return;
        if (msg.type === "session.ready") {
          setEngineAvailable(msg.payload.engine.available);
          resume();
          return;
        }
        if (msg.type === "error") {
          const waiting = msg.id ? pending.current.get(msg.id) : undefined;
          if (waiting && msg.id) {
            pending.current.delete(msg.id);
            waiting.reject(Object.assign(new Error(msg.payload.message), { code: msg.payload.code }));
            return;
          }
          if (msg.id === RESUME_ID && (msg.payload.code === "GAME_NOT_FOUND" || msg.payload.code === "SEAT_TOKEN_INVALID")) {
            dispatch({ type: "clearSeat" });  // the game is gone: forget it quietly
            return;
          }
          if (msg.payload.code === "STALE_PLY") return;  // the server follows up with a snapshot
          setLastError({ code: msg.payload.code, message: msg.payload.message, retryAfterMs: msg.payload.retryAfterMs, at: Date.now() });
          return;
        }
        if (msg.type === "analysis.result") {
          const waiting = msg.id ? pending.current.get(msg.id) : undefined;
          if (waiting && msg.id) { pending.current.delete(msg.id); waiting.resolve(msg.payload); }
          return;
        }
        dispatch({ type: "server", msg, now: performance.now() });
      };

      ws.onclose = () => {
        if (socketRef.current === ws) socketRef.current = null;
        failPending("connection lost");
        if (disposed) return;
        setStatus("closed");
        const delay = Math.min(10000, 500 * 2 ** Math.min(attempt, 5)) + Math.random() * 300;  // unlimited retries
        attempt += 1;
        timer = setTimeout(connect, delay);
      };
      ws.onerror = () => { /* onclose follows and schedules the retry */ };
    };

    connect();
    return () => {
      disposed = true;
      if (timer) clearTimeout(timer);
      const ws = socketRef.current;
      socketRef.current = null;
      if (ws) { ws.onclose = null; ws.close(); }
      failPending("connection closed");
    };
  }, [resume]);

  const room = session.room;

  return {
    status, engineAvailable, session, lastError,
    createGame: opts => {
      send("game.create", {
        name: opts.name, mode: opts.mode, color: opts.color ?? "white",
        ...(opts.timeControl ? { timeControl: opts.timeControl } : {}),
        ...(opts.mode === "engine" && opts.elo != null ? { engine: { elo: opts.elo } } : {})
      });
    },
    joinGame: (gameId, name) => { send("game.join", { gameId: gameId.trim(), name }); },
    move: (from, to, promotion) => {
      if (!room) return;
      send("game.move", { gameId: room.gameId, expectedPly: room.ply, from, to, ...(promotion ? { promotion } : {}) });
    },
    resign: () => { send("game.resign"); },
    offerDraw: () => { send("game.draw.offer"); },
    respondDraw: accept => { send("game.draw.respond", { accept }); },
    claimDraw: () => { send("game.draw.claim"); },
    offerRematch: () => { send("game.rematch.offer"); },
    respondRematch: accept => { send("game.rematch.respond", { accept }); },
    takeback: () => { send("game.takeback"); },
    engineRetry: () => { send("game.engine.retry"); },
    leave: () => {
      if (!sendRaw(encodeMessage("game.leave", undefined, `c${++counter.current}`))) dispatch({ type: "clearSeat" });
    },
    analyze: (fen, depth, multiPv = 3) => new Promise<AnalysisResult>((resolve, reject) => {
      for (const [id, p] of pending.current) { p.reject(new Error("superseded")); pending.current.delete(id); }
      const id = `a${++counter.current}`;
      pending.current.set(id, { resolve, reject });
      if (!sendRaw(encodeMessage("analysis.request", { fen, depth, multiPv }, id))) {
        pending.current.delete(id);
        reject(Object.assign(new Error("Not connected to the server."), { code: "OFFLINE" }));
      }
    }),
    cancelAnalysis: () => {
      for (const [id, p] of pending.current) { p.reject(new Error("cancelled")); pending.current.delete(id); }
      sendRaw(encodeMessage("analysis.cancel"));
    },
    dismissError: () => setLastError(null),
    dismissNotice: () => dispatch({ type: "notice", text: null })
  };
}
