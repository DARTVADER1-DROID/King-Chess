import { useEffect, useState, type FormEvent } from "react";
import type { ConnectionStatus } from "../hooks/useGameConnection.js";
import type { RoomView } from "../lib/gameState.js";
import Button from "./ui/Button.js";
import { Field, Section, Segmented, inputClass } from "./ui/Controls.js";

export const TIME_CONTROLS = [
  { id: "untimed", label: "Untimed", baseSeconds: 0, incrementSeconds: 0 },
  { id: "3+2", label: "3+2", baseSeconds: 180, incrementSeconds: 2 },
  { id: "5+0", label: "5+0", baseSeconds: 300, incrementSeconds: 0 },
  { id: "10+0", label: "10+0", baseSeconds: 600, incrementSeconds: 0 },
  { id: "15+10", label: "15+10", baseSeconds: 900, incrementSeconds: 10 }
] as const;
type TimeId = (typeof TIME_CONTROLS)[number]["id"];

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
  const [tcId, setTcId] = useState<TimeId>("untimed");
  const [copied, setCopied] = useState(false);
  const connected = status === "open";

  useEffect(() => {
    if (!copied) return;
    const t = setTimeout(() => setCopied(false), 2000);
    return () => clearTimeout(t);
  }, [copied]);

  function copyInviteCode() {
    if (!room) return;
    if (navigator.clipboard) void navigator.clipboard.writeText(room.gameId).then(() => setCopied(true)).catch(() => window.prompt("Copy the invite code:", room.gameId));
    else window.prompt("Copy the invite code:", room.gameId);
  }
  function submitJoin(event: FormEvent<HTMLFormElement>) {
    event.preventDefault();
    onJoin(joinCode.trim());
  }

  const tc = TIME_CONTROLS.find(t => t.id === tcId) ?? TIME_CONTROLS[0];

  if (room) {
    return (
      <Section title="Your game">
        {room.state === "waiting" && (
          <>
            <p className="text-xs text-mute">Invite code. Send it to your opponent.</p>
            <p className="mt-1 break-all rounded-lg bg-night px-3 py-2.5 text-sm font-medium text-ivory ring-1 ring-white/10 select-all">{room.gameId}</p>
          </>
        )}
        <div className="mt-3 grid grid-cols-2 gap-2 text-sm">
          <p className="rounded-lg bg-raised px-3 py-2"><span className="block text-xs text-mute">White</span>{room.players.white?.name ?? "Waiting"}</p>
          <p className="rounded-lg bg-raised px-3 py-2"><span className="block text-xs text-mute">Black</span>{room.players.black?.name ?? "Waiting"}</p>
        </div>
        <div className="mt-4 flex gap-2">
          {room.state === "waiting" && <Button variant="primary" className="flex-1" onClick={copyInviteCode} icon={copied ? "check" : undefined}>{copied ? "Copied" : "Copy invite code"}</Button>}
          <Button variant="secondary" className="flex-1" onClick={onLeave} icon="exit">Leave game</Button>
        </div>
      </Section>
    );
  }

  return (
    <>
      <Section title="Create a game" aside={<span className="text-xs text-mute">{connected ? "Server ready" : "Waiting for the server"}</span>}>
        <div className="grid gap-4">
          <Field label="Your name"><input className={inputClass} value={username} maxLength={24} onChange={e => onUsernameChange(e.target.value)} placeholder="Enter a name" /></Field>
          <div>
            <span className="mb-1.5 block text-sm font-medium text-ivory">Play as</span>
            <Segmented label="Play as" value={color} onChange={setColor} options={[{ value: "white", label: "White" }, { value: "black", label: "Black" }, { value: "random", label: "Random" }]} />
          </div>
          <div>
            <span className="mb-1.5 block text-sm font-medium text-ivory">Time control</span>
            <Segmented label="Time control" value={tcId} onChange={setTcId} options={TIME_CONTROLS.map(t => ({ value: t.id, label: t.label }))} />
          </div>
          <Button variant="primary" icon="plus" disabled={!connected || !username.trim()} onClick={() => onCreate({ color, timeControl: { baseSeconds: tc.baseSeconds, incrementSeconds: tc.incrementSeconds } })}>Create game</Button>
        </div>
      </Section>
      <Section title="Join with a code">
        <form onSubmit={submitJoin} className="grid gap-3">
          <input aria-label="Invite code" className={inputClass} value={joinCode} onChange={e => setJoinCode(e.target.value)} placeholder="Paste the invite code" />
          <Button type="submit" variant="secondary" disabled={!connected || !username.trim() || !joinCode.trim()}>Join game</Button>
        </form>
        <p className="mt-3 text-xs leading-relaxed text-mute">The server checks every move and keeps the clocks. If your connection drops, your seat is held for a minute.</p>
      </Section>
    </>
  );
}
