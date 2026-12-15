export interface BannerItem {
  id: string;
  tone: "info" | "warn" | "error";
  text: string;
  action?: { label: string; onClick(): void };
}

const TONES = {
  info: "bg-raised text-ivory ring-white/10",
  warn: "bg-signal/10 text-signal ring-signal/30",
  error: "bg-danger/10 text-danger ring-danger/30"
};

export default function Banners({ items }: { items: BannerItem[] }) {
  if (items.length === 0) return null;
  return (
    <div className="mb-4 grid gap-2" aria-live="polite">
      {items.map(b => (
        <div key={b.id} role={b.tone === "error" ? "alert" : "status"} className={`animate-rise flex items-center justify-between gap-3 rounded-xl px-4 py-3 text-sm ring-1 ${TONES[b.tone]}`}>
          <p className="min-w-0 leading-snug">{b.text}</p>
          {b.action && <button type="button" onClick={b.action.onClick} className="h-9 shrink-0 rounded-lg px-3 text-sm font-semibold ring-1 ring-current/40 hover:bg-white/5">{b.action.label}</button>}
        </div>
      ))}
    </div>
  );
}
