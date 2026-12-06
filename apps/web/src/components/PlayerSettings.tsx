import { AI_RATING_OPTIONS } from "../lib/aiRatings.js";

interface PlayerSettingsProps {
  playerName: string;
  onPlayerNameChange: (value: string) => void;
  humanColor: "white" | "black";
  onHumanColorChange: (value: "white" | "black") => void;
  aiRating: number | null;
  onAiRatingChange: (value: number | null) => void;
  analysisEnabled: boolean;
  onAnalysisEnabledChange: (value: boolean) => void;
  evaluationBarEnabled: boolean;
  onEvaluationBarEnabledChange: (value: boolean) => void;
}

function Toggle({ on, onChange }: { on: boolean; onChange: (v: boolean) => void }) {
  return <button type="button" role="switch" aria-checked={on} className={on ? "toggle-switch on" : "toggle-switch"} onClick={() => onChange(!on)}><span /></button>;
}

export default function PlayerSettings(props: PlayerSettingsProps) {
  return (
    <section className="player-settings side-card">
      <div className="card-title-row">
        <div><p className="eyebrow">PREFERENCES</p><h2>Player settings</h2></div>
        <span className="engine-icon">⚙</span>
      </div>
      <label className="settings-field">
        <span>PLAYER DISPLAY NAME</span>
        <input value={props.playerName} maxLength={24} onChange={event => props.onPlayerNameChange(event.target.value)} />
        <small>Shown to your opponent in online rooms.</small>
      </label>
      <div className="settings-grid">
        <label className="settings-field">
          <span>DEFAULT SIDE VS AI</span>
          <select value={props.humanColor} onChange={event => props.onHumanColorChange(event.target.value === "black" ? "black" : "white")}>
            <option value="white">Play White</option>
            <option value="black">Play Black</option>
          </select>
        </label>
        <label className="settings-field">
          <span>DEFAULT BOT RATING</span>
          <select value={props.aiRating ?? "max"} onChange={event => props.onAiRatingChange(event.target.value === "max" ? null : Number(event.target.value))}>
            {AI_RATING_OPTIONS.map(option => <option key={option.value} value={option.value}>{option.label}</option>)}
            <option value="max">Maximum · unrestricted</option>
          </select>
          <small>Stockfish UCI_Elo strength limiting. The server reports the supported range.</small>
        </label>
      </div>
      <div className="settings-preference">
        <div><strong>Analysis arrows</strong><small>Show engine arrows and candidate variations on the Analysis page.</small></div>
        <Toggle on={props.analysisEnabled} onChange={props.onAnalysisEnabledChange} />
      </div>
      <div className="settings-preference">
        <div><strong>Evaluation bar</strong><small>Show the White-versus-Black evaluation beside the board once a position is analysed.</small></div>
        <Toggle on={props.evaluationBarEnabled} onChange={props.onEvaluationBarEnabledChange} />
      </div>
    </section>
  );
}
