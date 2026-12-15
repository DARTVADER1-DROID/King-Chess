import type { AnalysisResult } from "../protocol.generated.js";
import { describeScore, formatScore, type Turn } from "../lib/evaluation.js";
import { ARROW_COLORS } from "./Board.js";
import Button from "./ui/Button.js";
import { Section, Segmented } from "./ui/Controls.js";

export const DEPTHS = [
  { value: 5, label: "Quick" },
  { value: 10, label: "Standard" },
  { value: 15, label: "Deep" },
  { value: 20, label: "Very deep" },
  { value: 22, label: "Maximum" }
] as const;

export interface ShownAnalysis { result: AnalysisResult; turn: Turn }

interface AnalysisPanelProps {
  depth: number;
  onDepth(value: number): void;
  analyzing: boolean;
  disabledReason: string | null;
  onAnalyze(): void;
  error: string;
  shown: ShownAnalysis | null;
  previewCandidate: number | null;
  onPreview(index: number): void;
  arrowsEnabled: boolean;
}

export default function AnalysisPanel(p: AnalysisPanelProps) {
  const a = p.shown;
  return (
    <>
      <Section title="Analyse this position">
        <p className="mb-2 text-sm text-mute">Search depth</p>
        <Segmented label="Search depth" value={p.depth} onChange={p.onDepth} options={DEPTHS.map(d => ({ value: d.value, label: d.label }))} />
        <Button variant="primary" className="mt-4 w-full" icon="chart" disabled={p.analyzing || p.disabledReason !== null} onClick={p.onAnalyze}>{p.analyzing ? "Analysing" : "Analyse position"}</Button>
        {p.disabledReason && <p className="mt-3 text-sm leading-relaxed text-mute">{p.disabledReason}</p>}
        {p.error && <p role="alert" className="mt-3 text-sm leading-relaxed text-danger">{p.error}</p>}
      </Section>
      {a && (
        <Section title="Result" aside={<span className="text-xs text-mute">depth {a.result.depth}</span>}>
          <div aria-live="polite">
            <p className="text-xl font-semibold text-ivory">{describeScore(a.result.score, a.turn)}</p>
            <p className="mt-1 text-sm text-mute">Best move <span className="font-semibold text-ivory">{a.result.bestMove ?? "none"}</span></p>
            {p.arrowsEnabled && a.result.lines.length > 0 && (
              <ul className="mt-4 grid gap-1.5">
                {a.result.lines.map((line, i) => (
                  <li key={line.rank}>
                    <button type="button" onClick={() => p.onPreview(i)} className={`flex h-11 w-full items-center gap-3 rounded-lg px-3 text-left text-sm transition ${p.previewCandidate === i ? "bg-raised ring-1 ring-white/15" : "hover:bg-white/5"}`}>
                      <i className="size-2.5 shrink-0 rounded-full" style={{ background: ARROW_COLORS[i % ARROW_COLORS.length] }} />
                      <span className="font-semibold text-ivory">{line.pv[0] ?? "none"}</span>
                      <span className="ml-auto tabular-nums text-mute">{formatScore(line.score, a.turn)}</span>
                    </button>
                  </li>
                ))}
              </ul>
            )}
            {a.result.pv.length > 0 && <p className="mt-4 text-xs leading-relaxed text-mute">Main line: {a.result.pv.join(" ")}</p>}
            <p className="mt-3 text-xs leading-relaxed text-mute">
              Scores are from White's side. {a.result.nodes.toLocaleString()} positions in {a.result.timeMs} ms{a.result.truncated ? ", stopped early at the time limit" : ""}{a.result.fromCache ? ", from cache" : ""}.
            </p>
          </div>
        </Section>
      )}
    </>
  );
}
