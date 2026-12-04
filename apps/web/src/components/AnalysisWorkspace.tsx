import type { AnalysisResponse } from "@king-chess/shared";

export interface AnalysisDepthOption { value: number; label: string; }
interface AnalysisWorkspaceProps {
  analysis: AnalysisResponse | null;
  analyzing: boolean;
  enabled: boolean;
  error: string;
  depth: number;
  depthOptions: AnalysisDepthOption[];
  disabled: boolean;
  previewCandidate: number | null;
  onDepthChange: (depth: number) => void;
  onAnalyze: () => void;
  onCandidateSelect: (index: number) => void;
}

const CANDIDATE_COLORS = ["#16a34a", "#d69e2e", "#e07a36"];

function scoreLabel(result: AnalysisResponse): string {
  if (!result.score) return "Evaluation unavailable";
  if (result.score.kind === "mate") {
    return result.score.value > 0
      ? `Mate in ${result.score.value}`
      : `Mated in ${Math.abs(result.score.value)}`;
  }
  const pawns = result.score.value / 100;
  return `${pawns > 0 ? "+" : ""}${pawns.toFixed(2)}`;
}

/** Analysis results are presentation-only; candidate selection emits an intent. */
export default function AnalysisWorkspace({
  analysis, analyzing, enabled, error, depth, depthOptions, disabled,
  previewCandidate, onDepthChange, onAnalyze, onCandidateSelect
}: AnalysisWorkspaceProps) {
  return (
    <section className="side-card analysis-card" aria-labelledby="analysis-workspace-title">
      <div className="card-title-row">
        <div><p className="eyebrow">POWERED BY STOCKFISH</p><h2 id="analysis-workspace-title">Position analysis</h2></div>
        <span className="engine-icon" aria-hidden="true">⌁</span>
      </div>
      <label className="field-label" htmlFor="analysis-depth">Analysis depth</label>
      <div className="depth-options" id="analysis-depth" role="group" aria-label="Analysis depth">
        {depthOptions.map(item => (
          <button key={item.value} type="button"
            className={depth === item.value ? "depth-option active" : "depth-option"}
            aria-pressed={depth === item.value}
            onClick={() => onDepthChange(item.value)}>
            {item.label}<small>{item.value}</small>
          </button>
        ))}
      </div>
      <button className="analyze-button" type="button" onClick={onAnalyze}
        disabled={!enabled || analyzing || disabled}>
        {analyzing ? <><span className="spinner" /> Analysing…</> : <>Analyse position <span>→</span></>}
      </button>
      {!enabled && <p className="analysis-note" role="status">Position analysis is disabled in player settings.</p>}
      {error && enabled && <p className="analysis-error" role="alert">{error}</p>}
      {analysis && enabled && (
        <div className="analysis-result" aria-live="polite">
          <div className="evaluation"><span>Evaluation</span><strong>{scoreLabel(analysis)}{analysis.score?.kind === "centipawns" ? " pawns" : ""}</strong></div>
          <div className="stat-row"><span>Best move</span><strong>{analysis.bestMove ?? "—"}</strong></div>
          {analysis.lines.length > 0 && (
            <div className="candidate-list">
              <span className="candidate-heading">Top candidate moves · select to preview</span>
              {analysis.lines.map((line, index) => (
                <button key={line.rank} type="button"
                  className={previewCandidate === index ? "candidate-row active" : "candidate-row"}
                  aria-pressed={previewCandidate === index}
                  onClick={() => onCandidateSelect(index)}>
                  <span className="candidate-rank" style={{ color: CANDIDATE_COLORS[index % CANDIDATE_COLORS.length] }}>{line.rank}</span>
                  <strong>{line.move ?? "—"}</strong>
                  <span>{line.score?.kind === "mate" ? (line.score.value > 0 ? `M${line.score.value}` : `−M${Math.abs(line.score.value)}`) : line.score ? (line.score.value / 100).toFixed(2) : "—"}</span>
                  <i style={{ background: CANDIDATE_COLORS[index % CANDIDATE_COLORS.length] }} />
                </button>
              ))}
            </div>
          )}
          <div className="stat-row"><span>Nodes</span><strong>{analysis.nodes?.toLocaleString() ?? "—"}</strong></div>
          <div className="stat-row"><span>Time</span><strong>{analysis.timeMs == null ? "—" : `${analysis.timeMs} ms`}</strong></div>
          <div className="pv-line"><span>Principal variation</span><p>{analysis.principalVariation.join("  ") || "No line returned"}</p></div>
          <small className="score-note">Score from the side-to-move perspective · depth {analysis.depth}</small>
        </div>
      )}
      <p className="engine-note">Deeper searches take longer. Engine availability depends on the server Stockfish installation.</p>
    </section>
  );
}
