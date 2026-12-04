import { useEffect, useRef, useState } from "react";
import { io, type Socket } from "socket.io-client";
import type {
  ClientToServerEvents,
  GameRoomSnapshot,
  ServerToClientEvents,
  SubmitMoveRequest
} from "@king-chess/shared";
import { API_BASE_URL } from "../lib/api.js";

type ChessSocket = Socket<ServerToClientEvents, ClientToServerEvents>;

export function useMultiplayerGame() {
  const socketRef = useRef<ChessSocket | null>(null);
  const [connected, setConnected] = useState(false);
  const [connectionStatus, setConnectionStatus] = useState<"connecting" | "connected" | "reconnecting" | "disconnected">("connecting");
  const [pendingAction, setPendingAction] = useState<"create" | "join" | null>(null);
  const [socketId, setSocketId] = useState<string | null>(null);
  const [room, setRoom] = useState<GameRoomSnapshot | null>(null);
  const [error, setError] = useState("");

  useEffect(() => {
    const socket = io(API_BASE_URL || undefined, {
      reconnection: true,
      reconnectionAttempts: 8,
      timeout: 10000
    }) as ChessSocket;
    socketRef.current = socket;

    socket.on("connect", () => {
      setConnected(true);
      setConnectionStatus("connected");
      setPendingAction(null);
      setSocketId(socket.id ?? null);
      setError(current => current.startsWith("Connection lost.") ? current : "");
    });
    socket.on("connect_error", () => {
      setConnected(false);
      setConnectionStatus("disconnected");
      setPendingAction(null);
      setError("Could not connect to the game server. Check the server URL and try again.");
    });
    socket.on("disconnect", reason => {
      setConnected(false);
      setConnectionStatus(reason === "io client disconnect" ? "disconnected" : "reconnecting");
      setPendingAction(null);
      setSocketId(null);
      setRoom(null);
      if (reason !== "io client disconnect") {
        setError("Connection lost. Any active room has ended; reconnect and create a new game.");
      }
    });
    socket.on("game:created", snapshot => {
      setPendingAction(null);
      setRoom(snapshot);
      setError("");
    });
    socket.on("game:joined", snapshot => {
      setPendingAction(null);
      setRoom(snapshot);
      setError("");
    });
    socket.on("game:state", snapshot => {
      setRoom(current => current?.gameId === snapshot.gameId ? snapshot : current);
    });
    socket.on("game:error", event => { setPendingAction(null); setError(event.message); });
    socket.io.on("reconnect_attempt", () => setConnectionStatus("reconnecting"));
    socket.io.on("reconnect", () => setConnectionStatus("connected"));
    socket.io.on("reconnect_failed", () => setConnectionStatus("disconnected"));
    socket.on("game:ended", event => {
      setRoom(current => current?.gameId === event.gameId ? null : current);
      setError(event.reason === "player-left"
        ? "The other player left the game."
        : "The other player disconnected. The game has ended.");
    });

    return () => {
      socket.io.off("reconnect_attempt");
      socket.io.off("reconnect");
      socket.io.off("reconnect_failed");
      socket.removeAllListeners();
      socket.disconnect();
      socketRef.current = null;
    };
  }, []);

  function createGame(username: string) {
    if (!socketRef.current?.connected) { setError("Connect to the game server before creating a room."); return; }
    setError("");
    setPendingAction("create");
    socketRef.current.emit("game:create", { username });
  }

  function joinGame(gameId: string, username: string) {
    if (!socketRef.current?.connected) { setError("Connect to the game server before joining a room."); return; }
    setError("");
    setPendingAction("join");
    socketRef.current.emit("game:join", { gameId, username });
  }

  function submitMove(gameId: string, from: string, to: string, promotion?: NonNullable<SubmitMoveRequest["promotion"]>) {
    socketRef.current?.emit("game:move", { gameId, from, to, ...(promotion ? { promotion } : {}) });
  }

  function offerDraw() { socketRef.current?.emit("game:draw-offer"); }

  function respondToDraw(accept: boolean) { socketRef.current?.emit("game:draw-response", { accept }); }

  function resign() { socketRef.current?.emit("game:resign"); }

  function leaveGame() {
    socketRef.current?.emit("game:leave");
    setRoom(null);
    setPendingAction(null);
    setError("");
  }

  return { connected, connectionStatus, pendingAction, socketId, room, error, createGame, joinGame, submitMove, offerDraw, respondToDraw, resign, leaveGame, clearError: () => setError("") };
}
