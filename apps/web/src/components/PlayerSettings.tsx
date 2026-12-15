import type { ReactNode } from "react";
import { AI_RATING_OPTIONS } from "../lib/aiRatings.js";
import { Field, Section, Segmented, Switch, inputClass } from "./ui/Controls.js";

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

function Row({ title, hint, control }: { title: string; hint: string; control: ReactNode }) {
  return (
    <div className="flex items-center justify-between gap-4 py-3">
      <div className="min-w-0"><p className="text-sm font-medium text-ivory">{title}</p><p className="mt-0.5 text-xs leading-relaxed text-mute">{hint}</p></div>
      {control}
    </div>
  );
}

export default function PlayerSettings(p: PlayerSettingsProps) {
  const ratings = [...AI_RATING_OPTIONS.map(o => ({ value: o.value as number | "max", label: String(o.value) })), { value: "max" as const, label: "Maximum" }];
  return (
    <>
      <Section title="Player">
        <Field label="Display name" hint="Your opponent sees this in online games.">
          <input className={inputClass} value={p.playerName} maxLength={24} onChange={e => p.onPlayerNameChange(e.target.value)} />
        </Field>
      </Section>
      <Section title="Playing the computer">
        <div className="grid gap-4">
          <div>
            <span className="mb-1.5 block text-sm font-medium text-ivory">Your side</span>
            <Segmented label="Your side" value={p.humanColor} onChange={p.onHumanColorChange} options={[{ value: "white", label: "White" }, { value: "black", label: "Black" }]} />
          </div>
          <div>
            <span className="mb-1.5 block text-sm font-medium text-ivory">Bot rating</span>
            <Segmented label="Bot rating" value={p.aiRating ?? "max"} onChange={v => p.onAiRatingChange(v === "max" ? null : Number(v))} options={ratings} />
            <span className="mt-1.5 block text-xs leading-relaxed text-mute">Strength is limited with Stockfish's Elo setting. The server reports the range its engine supports.</span>
          </div>
        </div>
      </Section>
      <Section title="Analysis">
        <div className="divide-y divide-white/8">
          <Row title="Engine arrows" hint="Show suggested moves and variations on the board." control={<Switch label="Engine arrows" on={p.analysisEnabled} onChange={p.onAnalysisEnabledChange} />} />
          <Row title="Evaluation bar" hint="Show who is ahead beside the board once a position is analysed." control={<Switch label="Evaluation bar" on={p.evaluationBarEnabled} onChange={p.onEvaluationBarEnabledChange} />} />
        </div>
      </Section>
    </>
  );
}
