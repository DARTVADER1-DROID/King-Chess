import { useEffect, useState, type FormEvent } from "react";
import type { ConnectionStatus } from "../hooks/useGameConnection.js";
import type { RoomView } from "../lib/gameState.js";

export const TIME_CONTROLS = [
  { id: "untimed", label: "Untimed", baseSeconds: 0, incrementSeconds: 0 },
  { id: "3+2", label: "Blitz 3+2", baseSeconds: 180, incrementSeconds: 2 },
  { id: "5+0", label: "Blitz 5+0", baseSeconds: 300, incrementSeconds: 0 },
  { id: "10+0", label: "Rapid 10+0", baseSeconds: 600, incrementSeconds: 0 },
  { id: "15+10", label: "Rapid 15+10", baseSeconds: 900, incrementSeconds: 10 }
] as const;

interface OnlinePanelProps {
  status: ConnectionStatus;
  room: RoomView | null;
  username: string;
  onUsernameChange(value: string): void;
  onCreate(opts: { color: "white" | "black" | "random"; timeControl: { baseSeconds: number; incrementSeconds: number } }): void;
  onJoin(code: string): void;
  onLeave(): void;
}

export default function OnlinePanel({ status, room, username, onUsernameChange, onCreate, onJoin, onLeave }: OnlinePanelProps) {
  const [joinCode, setJoinCode] = useState("");
  const [color, setColor] = useState<"white" | "black" | "random">("white");
  const [tcId, setTcId] = useState<(typeof TIME_CONTROLS)[number]["id"]>("untimed");
  const [copied, setCopied] = useState(false);
  const connected = status === "open";
  useEffect(() => {
    if (!copied) return;
    const t = setTimeout(() => setCopied(false), 2000);  // CLI-11: the label resets
    return () => clearTimeout(t);
  }, [copied]);

  function copyInviteCode() {
    if (!room) return;
    const done = () => setCopied(true);
    if (navigator.clipboard) void navigator.clipboard.writeText(room.gameId).then(done).catch(() => window.prompt("Copy the invite code:", room.gameId));
    else window.prompt("Copy the invite code:", room.gameId);  // plain HTTP has no clipboard API
  }

  function submitJoin(event: FormEvent<HTMLFormElement>) {
    event.preventDefault();
    onJoin(joinCode.trim());
  }

  const tc = TIME_CONTROLS.find(t => t.id === tcId) ?? TIME_CONTROLS[0];
  return (
    <section className="multiplayer-panel">
      <div className="multiplayer-heading">
        <div><p className="eyebrow">PLAY WITH A FRIEND</p><h2>Multiplayer</h2></div>
        <span className={`connection-label ${connected ? "connected" : ""}`}><i />{connected ? "Realtime connected" : status === "closed" ? "Reconnecting…" : "Connecting to realtime server"}</span>
      </div>
      {room ? (
        <div className="room-active">
          <div className="room-code"><span>INVITE CODE</span><strong>{room.gameId}</strong></div>
          <div className="room-players">
            <span>♔ {room.players.white?.name ?? "Waiting for White"}</span>
            <span>♚ {room.players.black?.name ?? "Waiting for Black"}</span>
          </div>
          <div className="room-actions">
            {room.state === "waiting" && <button className="lobby-button" onClick={copyInviteCode}>{copied ? "Copied" : "Copy invite code"}</button>}
            <button className="lobby-button secondary" onClick={onLeave}>Leave game</button>
          </div>
        </div>
      ) : (
        <div className="lobby-controls">
          <label className="lobby-field"><span>YOUR NAME</span><input value={username} maxLength={24} onChange={event => onUsernameChange(event.target.value)} placeholder="Enter a name" /></label>
          <label className="lobby-field"><span>PLAY AS</span>
            <select value={color} onChange={event => setColor(event.target.value as "white" | "black" | "random")}>
              <option value="white">White</option><option value="black">Black</option><option value="random">Random</option>
            </select>
          </label>
          <label className="lobby-field"><span>TIME</span>
            <select value={tcId} onChange={event => setTcId(event.target.value as typeof tcId)}>
              {TIME_CONTROLS.map(t => <option key={t.id} value={t.id}>{t.label}</option>)}
            </select>
          </label>
          <button className="lobby-button" onClick={() => onCreate({ color, timeControl: { baseSeconds: tc.baseSeconds, incrementSeconds: tc.incrementSeconds } })} disabled={!connected || !username.trim()}>Create game</button>
          <form className="join-form" onSubmit={submitJoin}>
            <input aria-label="Invite code" value={joinCode} onChange={event => setJoinCode(event.target.value)} placeholder="Paste invite code" />
            <button className="lobby-button secondary" type="submit" disabled={!connected || !username.trim() || !joinCode.trim()}>Join game</button>
          </form>
        </div>
      )}
      <p className="multiplayer-note">Create a room and share its invite code. The server validates every move, keeps the clocks, and holds your seat if your connection drops.</p>
    </section>
  );
}
