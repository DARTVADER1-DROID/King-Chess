import type { AnalysisResult } from "../protocol.generated.js";
import { describeScore, formatScore, type Turn } from "../lib/evaluation.js";
import { ARROW_COLORS } from "./Board.js";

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
  disabledReason: string | null;  // why the button is unavailable (locked in a live game, game over, ...)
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
    <section className="side-card analysis-card">
      <div className="card-title-row"><div><p className="eyebrow">POWERED BY STOCKFISH</p><h2>Position analysis</h2></div><span className="engine-icon">⌁</span></div>
      <label className="field-label" htmlFor="depth">Analysis depth</label>
      <div className="depth-options" id="depth">
        {DEPTHS.map(item => <button key={item.value} className={p.depth === item.value ? "depth-option active" : "depth-option"} onClick={() => p.onDepth(item.value)}>{item.label}<small>{item.value}</small></button>)}
      </div>
      <button className="analyze-button" onClick={p.onAnalyze} disabled={p.analyzing || p.disabledReason !== null}>
        {p.analyzing ? <><span className="spinner" /> Analysing…</> : <>Analyse position <span>→</span></>}
      </button>
      {p.disabledReason && <p className="analysis-note">{p.disabledReason}</p>}
      {p.error && <p className="analysis-error" role="alert">{p.error}</p>}
      {a && (
        <div className="analysis-result" aria-live="polite">
          <div className="evaluation"><span>Evaluation</span><strong>{describeScore(a.result.score, a.turn)}</strong></div>
          <div className="stat-row"><span>Best move</span><strong>{a.result.bestMove ?? "—"}</strong></div>
          {p.arrowsEnabled && a.result.lines.length > 0 && (
            <div className="candidate-list">
              <span className="candidate-heading">Top candidate moves · tap to preview</span>
              {a.result.lines.map((line, index) => (
                <button key={line.rank} className={p.previewCandidate === index ? "candidate-row active" : "candidate-row"} onClick={() => p.onPreview(index)}>
                  <span className="candidate-rank" style={{ color: ARROW_COLORS[index % ARROW_COLORS.length] }}>{line.rank}</span>
                  <strong>{line.pv[0] ?? "—"}</strong>
                  <span>{formatScore(line.score, a.turn)}</span>
                  <i style={{ background: ARROW_COLORS[index % ARROW_COLORS.length] }} />
                </button>
              ))}
            </div>
          )}
          <div className="stat-row"><span>Nodes</span><strong>{a.result.nodes.toLocaleString()}</strong></div>
          <div className="stat-row"><span>Time</span><strong>{a.result.timeMs} ms</strong></div>
          <div className="pv-line"><span>Principal variation</span><p>{a.result.pv.join("  ") || "No line returned"}</p></div>
          <small className="score-note">Scores are from White's point of view · depth {a.result.depth}{a.result.truncated ? " · stopped early at the time limit" : ""}{a.result.fromCache ? " · cached" : ""}</small>
        </div>
      )}
      <p className="engine-note">Deeper searches take longer. Analysis is unavailable while you are playing a live online game.</p>
    </section>
  );
}
