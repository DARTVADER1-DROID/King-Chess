// Thin, typed helpers over the generated protocol types. No React, no browser APIs.
import type { ClientMessage, ServerMessage } from "../protocol.generated.js";

export type ClientPayload<T extends ClientMessage["type"]> = Extract<ClientMessage, { type: T }>["payload"];

export function encodeMessage<T extends ClientMessage["type"]>(type: T, payload?: ClientPayload<T>, id?: string): string {
  const message: Record<string, unknown> = { v: 1, type };
  if (id) message.id = id;
  if (payload !== undefined) message.payload = payload;
  return JSON.stringify(message);
}

export function decodeServerMessage(text: string): ServerMessage | null {
  let value: unknown;
  try {
    value = JSON.parse(text);
  } catch {
    return null;
  }
  if (typeof value !== "object" || value === null) return null;
  const candidate = value as { v?: unknown; type?: unknown; payload?: unknown };
  if (candidate.v !== 1 || typeof candidate.type !== "string" || typeof candidate.payload !== "object" || candidate.payload === null) return null;
  return value as ServerMessage;
}

export function websocketUrl(apiBase: string, pageOrigin: string): string {
  const base = apiBase || pageOrigin;
  return base.replace(/^http/, "ws").replace(/\/$/, "") + "/ws";
}
