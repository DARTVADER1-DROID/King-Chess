import type { ReactNode } from "react";

export const inputClass =
  "h-11 w-full rounded-lg bg-raised px-3 text-sm text-ivory ring-1 ring-white/10 placeholder:text-mute focus:ring-2 focus:ring-signal outline-hidden";

export function Field({ label, hint, children }: { label: string; hint?: string; children: ReactNode }) {
  return (
    <label className="block">
      <span className="mb-1.5 block text-sm font-medium text-ivory">{label}</span>
      {children}
      {hint && <span className="mt-1.5 block text-xs leading-relaxed text-mute">{hint}</span>}
    </label>
  );
}

interface SegmentedProps<T extends string | number> {
  label: string;
  value: T;
  options: ReadonlyArray<{ value: T; label: string }>;
  onChange: (value: T) => void;
}

export function Segmented<T extends string | number>({ label, value, options, onChange }: SegmentedProps<T>) {
  return (
    <div role="radiogroup" aria-label={label} className="flex flex-wrap gap-1.5">
      {options.map(o => {
        const on = o.value === value;
        return (
          <button
            key={String(o.value)}
            type="button"
            role="radio"
            aria-checked={on}
            onClick={() => onChange(o.value)}
            className={`h-10 min-w-12 rounded-lg px-3 text-sm font-medium transition ${on ? "bg-signal/15 text-signal ring-1 ring-signal/50" : "bg-raised text-mute ring-1 ring-white/10 hover:text-ivory"}`}
          >
            {o.label}
          </button>
        );
      })}
    </div>
  );
}

export function Switch({ on, onChange, label }: { on: boolean; onChange: (v: boolean) => void; label: string }) {
  return (
    <button
      type="button"
      role="switch"
      aria-checked={on}
      aria-label={label}
      onClick={() => onChange(!on)}
      className={`relative h-7 w-12 shrink-0 rounded-full transition ${on ? "bg-signal" : "bg-raised ring-1 ring-white/10"}`}
    >
      <span className={`absolute top-1 size-5 rounded-full transition-all ${on ? "left-6 bg-night" : "left-1 bg-mute"}`} />
    </button>
  );
}

export function Section({ title, children, aside }: { title: string; children: ReactNode; aside?: ReactNode }) {
  return (
    <section className="px-4 py-4 sm:px-5">
      <div className="mb-3 flex items-center justify-between gap-3">
        <h2 className="text-base font-semibold text-ivory">{title}</h2>
        {aside}
      </div>
      {children}
    </section>
  );
}

export function Panel({ children, className = "" }: { children: ReactNode; className?: string }) {
  return <div className={`divide-y divide-white/8 overflow-hidden rounded-xl bg-panel ring-1 ring-white/8 ${className}`}>{children}</div>;
}
