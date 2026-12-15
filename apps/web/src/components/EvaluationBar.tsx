interface EvaluationBarProps {
  label: string;
  whitePercent: number;
  flipped: boolean;
}

// White's share fills from White's side of the board.
export default function EvaluationBar({ label, whitePercent, flipped }: EvaluationBarProps) {
  const pct = Math.max(0, Math.min(100, whitePercent));
  return (
    <div className="flex w-9 shrink-0 flex-col items-center gap-2" role="img" aria-label={`Evaluation ${label} from White's side`}>
      <span className="text-xs font-semibold tabular-nums text-ivory">{label}</span>
      <div className={`relative w-3 flex-1 overflow-hidden rounded-full bg-[#232b36] ring-1 ring-white/10`}>
        <div className={`absolute inset-x-0 bg-[#f3eee2] transition-all duration-500 ${flipped ? "top-0" : "bottom-0"}`} style={{ height: `${pct}%` }} />
        <div className="absolute inset-x-0 top-1/2 h-px bg-night/40" />
      </div>
    </div>
  );
}
