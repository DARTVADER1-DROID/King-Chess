import { useEffect, useState } from "react";
import type { Color } from "../protocol.generated.js";
import { formatClock, remainingMs, type RoomView } from "../lib/gameState.js";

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
  return <span className={`clock${running ? " running" : ""}${ms < 20000 ? " low" : ""}`} aria-label={`${color} clock`}>{formatClock(ms)}</span>;
}
