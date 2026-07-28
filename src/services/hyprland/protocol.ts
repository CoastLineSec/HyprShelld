import type {
  ActiveWorkspace,
  HyprlandClientState,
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

export function parseMonitorAttachmentClients(
  payload: string,
): HyprlandResult<readonly HyprlandClientState[]> {
  let value: unknown
  try {
    value = JSON.parse(payload)
  } catch {
    return {
      ok: false,
      code: "invalid-json",
      message: "Hyprland returned malformed client JSON",
    }
  }
  if (!Array.isArray(value)) {
    return {
      ok: false,
      code: "invalid-response",
      message: "Hyprland client response is not an array",
    }
  }

  const clients: HyprlandClientState[] = []
  for (const client of value) {
    if (
      !isObject(client) ||
      !isObject(client.workspace) ||
      typeof client.workspace.id !== "number" ||
      !Number.isInteger(client.workspace.id) ||
      typeof client.fullscreen !== "number" ||
      !Number.isInteger(client.fullscreen) ||
      client.fullscreen < 0 ||
      client.fullscreen > 2 ||
      typeof client.mapped !== "boolean" ||
      typeof client.hidden !== "boolean"
    ) {
      return {
        ok: false,
        code: "invalid-response",
        message: "Hyprland client response has an unexpected shape",
      }
    }
    clients.push(Object.freeze({
      workspaceId: client.workspace.id,
      fullscreen: client.fullscreen,
      mapped: client.mapped,
      hidden: client.hidden,
    }))
  }
  return {
    ok: true,
    value: Object.freeze(clients),
  }
}
