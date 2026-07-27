import type { ActiveWorkspace, HyprlandResult } from "./types.ts"

function isObject(value: unknown): value is Record<string, unknown> {
  return typeof value === "object" && value !== null && !Array.isArray(value)
}

export function parseActiveWorkspace(payload: string): HyprlandResult<ActiveWorkspace> {
  let value: unknown
  try {
    value = JSON.parse(payload)
  } catch {
    return {
      ok: false,
      code: "invalid-json",
      message: "Hyprland returned malformed active-workspace JSON",
    }
  }
  if (
    !isObject(value) ||
    typeof value.id !== "number" ||
    !Number.isInteger(value.id) ||
    typeof value.name !== "string" ||
    value.name.length === 0 ||
    typeof value.monitor !== "string" ||
    value.monitor.length === 0
  ) {
    return {
      ok: false,
      code: "invalid-response",
      message: "Hyprland active-workspace response has an unexpected shape",
    }
  }
  return {
    ok: true,
    value: Object.freeze({
      id: value.id,
      name: value.name,
      monitor: value.monitor,
    }),
  }
}
