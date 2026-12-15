export default function MoveList({ moves, className = "" }: { moves: readonly string[]; className?: string }) {
  if (moves.length === 0) return <p className="py-6 text-center text-sm text-mute">No moves yet. Make the first move on the board.</p>;
  const rows = Math.ceil(moves.length / 2);
  return (
    <ol className={`grid gap-px ${className}`}>
      {Array.from({ length: rows }, (_, i) => {
        const w = moves[i * 2];
        const b = moves[i * 2 + 1];
        const lastIsW = i * 2 === moves.length - 1;
        const lastIsB = i * 2 + 1 === moves.length - 1;
        return (
          <li key={i} className="grid grid-cols-[2.25rem_1fr_1fr] items-center rounded-md px-2 py-1.5 text-sm odd:bg-white/[.03]">
            <span className="text-mute">{i + 1}</span>
            <span className={lastIsW ? "font-semibold text-signal" : "text-ivory"}>{w}</span>
            <span className={lastIsB ? "font-semibold text-signal" : "text-ivory"}>{b ?? ""}</span>
          </li>
        );
      })}
    </ol>
  );
}
