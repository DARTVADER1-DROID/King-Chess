import { useEffect, useState } from "react";
import type { Color } from "../protocol.generated.js";
import { formatClock, remainingMs, type RoomView } from "../lib/gameState.js";

// The clock is the one loud thing on screen: large condensed digits in fixed-width cells (so the face never
// jitters while it ticks), lit amber while it is running and red in the last twenty seconds.
export function ClockFace({ ms, running }: { ms: number; running: boolean }) {
  const low = ms < 20000;
  const tone = low && running ? "text-danger" : running ? "text-signal" : "text-ivory/70";
  return (
    <span
      className={`inline-flex items-baseline rounded-lg bg-night/70 px-3 py-1.5 font-display text-[1.7rem] leading-none sm:text-[2rem] ring-1 ${running ? "ring-signal/40 animate-glow" : "ring-white/10"} ${tone}`}
      role="timer"
    >
      {formatClock(ms).split("").map((ch, i) => (ch === ":" ? <span key={i} className="clock-sep">:</span> : <span key={i} className="clock-digit">{ch}</span>))}
    </span>
  );
}

export default function Clock({ room, color }: { room: RoomView; color: Color }) {
  const [, tick] = useState(0);
  const running = room.state === "active" && room.clocks?.running === color;
  useEffect(() => {
    if (!running) return;
    const id = setInterval(() => tick(n => n + 1), 250);
    return () => clearInterval(id);
  }, [running]);
  const ms = remainingMs(room, color, performance.now());
  if (ms === null) return null;
  return <ClockFace ms={ms} running={running} />;
}
