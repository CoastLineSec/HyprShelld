import type {
  ActiveWorkspace,
  HyprlandResult,
  MonitorWorkspace,
} from "./types.ts"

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

export function parseMonitorWorkspaces(
  payload: string,
): HyprlandResult<readonly MonitorWorkspace[]> {
  let value: unknown
  try {
    value = JSON.parse(payload)
  } catch {
    return {
      ok: false,
      code: "invalid-json",
      message: "Hyprland returned malformed monitor JSON",
    }
  }
  if (!Array.isArray(value)) {
    return {
      ok: false,
      code: "invalid-response",
      message: "Hyprland monitor response is not an array",
    }
  }

  const seen = new Set<string>()
  const workspaces: MonitorWorkspace[] = []
  for (const monitor of value) {
    if (
      !isObject(monitor) ||
      typeof monitor.name !== "string" ||
      monitor.name.length === 0 ||
      typeof monitor.focused !== "boolean" ||
      !isObject(monitor.activeWorkspace) ||
      typeof monitor.activeWorkspace.id !== "number" ||
      !Number.isInteger(monitor.activeWorkspace.id) ||
      typeof monitor.activeWorkspace.name !== "string" ||
      seen.has(monitor.name)
    ) {
      return {
        ok: false,
        code: "invalid-response",
        message: "Hyprland monitor response has an unexpected shape",
      }
    }
    seen.add(monitor.name)
    workspaces.push(Object.freeze({
      id: monitor.activeWorkspace.id,
      name: monitor.activeWorkspace.name,
      monitor: monitor.name,
      focused: monitor.focused,
    }))
  }
  return {
    ok: true,
    value: Object.freeze(workspaces),
  }
}
