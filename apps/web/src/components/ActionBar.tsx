import { Icon, type IconName } from "./ui/icons.js";

export interface ActionItem {
  id: string;
  label: string;
  short?: string;  // used on narrow screens
  icon: IconName;
  onClick(): void;
  disabled?: boolean;
  tone?: "default" | "danger" | "attention";
}

const TONES = {
  default: "text-ivory/85 ring-white/8 hover:bg-raised",
  danger: "text-danger ring-danger/25 hover:bg-danger/10",
  attention: "text-signal ring-signal/40 bg-signal/10 hover:bg-signal/15"
};

export default function ActionBar({ actions }: { actions: ActionItem[] }) {
  return (
    <div className={actions.length <= 5 ? "grid auto-cols-fr grid-flow-col gap-2" : "grid grid-cols-3 gap-2 sm:grid-cols-6"} role="toolbar" aria-label="Game actions">
      {actions.map(a => (
        <button
          key={a.id}
          type="button"
          onClick={a.onClick}
          disabled={a.disabled}
          className={`flex min-h-14 min-w-0 flex-col items-center justify-center gap-1 rounded-xl bg-panel px-2 py-2 text-xs font-medium ring-1 transition active:scale-[.97] disabled:opacity-35 ${TONES[a.tone ?? "default"]}`}
        >
          <Icon name={a.icon} className="size-5" />
          <span className="sm:hidden">{a.short ?? a.label}</span>
          <span className="hidden sm:inline">{a.label}</span>
        </button>
      ))}
    </div>
  );
}
