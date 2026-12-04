import { useState, type FormEvent } from "react";
import type { GameRoomSnapshot } from "@king-chess/shared";

type ConnectionStatus = "connecting" | "connected" | "reconnecting" | "disconnected";
type Props = {
  connectionStatus: ConnectionStatus;
  connected: boolean;
  pendingAction: "create" | "join" | null;
  room: GameRoomSnapshot | null;
  error: string;
  username: string;
  onUsernameChange: (value: string) => void;
  onCreateGame: () => void;
  onJoinGame: (gameId: string) => void;
  onLeaveGame: () => void;
};

const connectionCopy: Record<ConnectionStatus, string> = {
  connecting: "Connecting to game server",
  connected: "Realtime connected",
  reconnecting: "Connection interrupted · retrying",
  disconnected: "Game server unavailable"
};

export default function OnlineWorkspace({
  connectionStatus, connected, pendingAction, room, error, username,
  onUsernameChange, onCreateGame, onJoinGame, onLeaveGame
}: Props) {
  const [inviteCode, setInviteCode] = useState("");
  const [copied, setCopied] = useState(false);
  const [copyError, setCopyError] = useState("");

  async function copyInviteCode() {
    if (!room) return;
    try {
      if (!navigator.clipboard?.writeText) throw new Error("Clipboard access is unavailable in this browser.");
      await navigator.clipboard.writeText(room.gameId);
      setCopied(true);
      setCopyError("");
    } catch {
      setCopied(false);
      setCopyError("Could not copy the invite code. Select and copy it manually.");
    }
  }

  function submitJoin(event: FormEvent<HTMLFormElement>) {
    event.preventDefault();
    const code = inviteCode.trim();
    if (code && connected && username.trim()) onJoinGame(code);
  }

  const roomPhase = room?.phase === "waiting" ? "Waiting for opponent"
    : room?.phase === "active" ? "Game in progress"
    : room?.phase === "finished" ? "Game finished" : "";

  return (
    <section className="multiplayer-panel" aria-labelledby="multiplayer-title">
      <div className="multiplayer-heading">
        <div><p className="eyebrow">PLAY WITH A FRIEND</p><h2 id="multiplayer-title">Multiplayer</h2></div>
        <span className={`connection-label ${connectionStatus}`} role="status" aria-live="polite">
          <i aria-hidden="true" />{connectionCopy[connectionStatus]}
        </span>
      </div>

      {room ? (
        <div className="online-room">
          <div className="online-room-summary">
            <div className="room-code">
              <span>INVITE CODE</span>
              <strong aria-label={`Invite code ${room.gameId}`}>{room.gameId}</strong>
            </div>
            <span className={`room-phase room-phase-${room.phase}`}>{roomPhase}</span>
          </div>
          <div className="online-player-list" aria-label="Room players">
            <div className="online-player">
              <span className="online-player-piece" aria-hidden="true">♔</span>
              <span><strong>{room.players.white.username}</strong><small>White · Room creator</small></span>
            </div>
            <div className="online-player">
              <span className="online-player-piece" aria-hidden="true">♚</span>
              <span><strong>{room.players.black?.username ?? "Waiting for opponent"}</strong><small>{room.players.black ? "Black · Joined" : "Black · Open seat"}</small></span>
            </div>
          </div>
          {room.phase === "waiting" && <p className="multiplayer-note">Share this invite code with your opponent. The game starts when they join as Black.</p>}
          {room.phase === "active" && <p className="multiplayer-note">Both players are connected. Moves and results are confirmed by the game server.</p>}
          {room.phase === "finished" && <p className="multiplayer-note">This room has finished. Leave the room to create or join another game.</p>}
          <div className="room-actions">
            <button className="lobby-button" type="button" onClick={() => void copyInviteCode()}>{copied ? "Copied" : "Copy invite code"}</button>
            <button className="lobby-button secondary" type="button" onClick={onLeaveGame}>Leave game</button>
          </div>
          {copyError && <p className="multiplayer-error" role="alert">{copyError}</p>}
        </div>
      ) : (
        <div className="online-lobby">
          <div className="lobby-intro">
            <strong>Create a private room or join with an invite code.</strong>
            <span>No account required. Your display name is visible to your opponent.</span>
          </div>
          <label className="lobby-field">
            <span>YOUR DISPLAY NAME</span>
            <input value={username} maxLength={24} onChange={event => onUsernameChange(event.target.value)}
              placeholder="Enter a name" autoComplete="nickname" />
          </label>
          <div className="lobby-actions">
            <button className="lobby-button" type="button" onClick={onCreateGame}
              disabled={!connected || !username.trim() || pendingAction !== null}>
              {pendingAction === "create" ? "Creating room…" : "Create room"}
            </button>
            <span className="lobby-or" aria-hidden="true">OR</span>
            <form className="join-form" onSubmit={submitJoin}>
              <label className="visually-hidden" htmlFor="online-invite-code">Invite code</label>
              <input id="online-invite-code" value={inviteCode}
                onChange={event => setInviteCode(event.target.value)}
                placeholder="Paste invite code" autoComplete="off" spellCheck={false} />
              <button className="lobby-button secondary" type="submit"
                disabled={!connected || !username.trim() || !inviteCode.trim() || pendingAction !== null}>{pendingAction === "join" ? "Joining room…" : "Join room"}</button>
            </form>
          </div>
        </div>
      )}
      {error && <p className="multiplayer-error" role="alert">{error}</p>}
      {!connected && !error && <p className="multiplayer-note">The room controls will become available when the realtime server connection is ready.</p>}
    </section>
  );
}
