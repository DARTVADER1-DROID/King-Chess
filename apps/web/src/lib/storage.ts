// localStorage / sessionStorage that never throws (private mode, blocked storage, SSR).
export interface SafeStorage {
  get(key: string): string | null;
  set(key: string, value: string): void;
  remove(key: string): void;
}

function wrap(kind: "localStorage" | "sessionStorage"): SafeStorage {
  const area = (): Storage | null => {
    try {
      const g = globalThis as unknown as Record<string, Storage | undefined>;
      return g[kind] ?? null;
    } catch {
      return null;
    }
  };
  return {
    get(key) { try { return area()?.getItem(key) ?? null; } catch { return null; } },
    set(key, value) { try { area()?.setItem(key, value); } catch { /* storage unavailable: keep running */ } },
    remove(key) { try { area()?.removeItem(key); } catch { /* ignore */ } }
  };
}

export const local = wrap("localStorage");
export const session = wrap("sessionStorage");

export function readBool(store: SafeStorage, key: string, fallback: boolean): boolean {
  const v = store.get(key);
  return v === "true" ? true : v === "false" ? false : fallback;
}
