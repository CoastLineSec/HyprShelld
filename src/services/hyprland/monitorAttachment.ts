import type { BarAttachment } from "../../bar/geometry.ts"

/**
 * Derives per-monitor bar attachment from authoritative Hyprland state.
 *
 * Hyprland reports a window's effective mode as an integer matching
 * `eFullscreenMode`: 0 none, 1 maximized, 2 fullscreen. Maximized attaches
 * the panel while fullscreen takes precedence and hides it.
 *
 * `fullscreenClient` is the mode a client asked for and is never used here,
 * because the compositor may not have honoured it.
 */

export const FULLSCREEN_MODE_NONE = 0
export const FULLSCREEN_MODE_MAXIMIZED = 1
export const FULLSCREEN_MODE_FULLSCREEN = 2

export interface HyprlandMonitorState {
  readonly name: string
  readonly activeWorkspaceId: number
}

export interface HyprlandClientState {
  readonly workspaceId: number
  readonly fullscreen: number
  readonly mapped: boolean
  readonly hidden: boolean
}

export type MonitorAttachmentReason =
  | "active-workspace-maximized"
  | "active-workspace-fullscreen"
  | "active-workspace-not-maximized"

export type MonitorWorkspaceState = "normal" | "maximized" | "fullscreen"

export interface MonitorAttachmentStatus {
  readonly monitor: string
  readonly activeWorkspaceId: number
  readonly attachment: BarAttachment
  readonly workspaceState: MonitorWorkspaceState
  readonly reason: MonitorAttachmentReason
}

/**
 * A monitor is attached when its **active** workspace holds a visible
 * maximized window.
 *
 * Matching on the monitor's active workspace rather than on the client's
 * reported monitor is what makes workspace switching correct: a maximized
 * window parked on an inactive workspace is not on screen and must not attach
 * the bar, even though it still names that monitor.
 */
export function resolveMonitorAttachment(
  monitors: readonly HyprlandMonitorState[],
  clients: readonly HyprlandClientState[],
): ReadonlyMap<string, BarAttachment> {
  return new Map(
    resolveMonitorAttachmentStatus(monitors, clients).map(
      ({ monitor, attachment }) => [monitor, attachment],
    ),
  )
}

/** Diagnostic view of the same authoritative attachment result. */
export function resolveMonitorAttachmentStatus(
  monitors: readonly HyprlandMonitorState[],
  clients: readonly HyprlandClientState[],
): readonly MonitorAttachmentStatus[] {
  const maximizedWorkspaces = new Set<number>()
  const fullscreenWorkspaces = new Set<number>()
  for (const client of clients) {
    if (!client.mapped || client.hidden) continue
    if (client.fullscreen === FULLSCREEN_MODE_FULLSCREEN) {
      fullscreenWorkspaces.add(client.workspaceId)
    } else if (client.fullscreen === FULLSCREEN_MODE_MAXIMIZED) {
      maximizedWorkspaces.add(client.workspaceId)
    }
  }
  return Object.freeze(monitors.map((monitor) => {
    const workspaceState: MonitorWorkspaceState =
      fullscreenWorkspaces.has(monitor.activeWorkspaceId)
        ? "fullscreen"
        : maximizedWorkspaces.has(monitor.activeWorkspaceId)
          ? "maximized"
          : "normal"
    const state: BarAttachment = workspaceState === "maximized"
      ? "attached"
      : "floating"
    return Object.freeze({
      monitor: monitor.name,
      activeWorkspaceId: monitor.activeWorkspaceId,
      attachment: state,
      workspaceState,
      reason: workspaceState === "fullscreen"
        ? "active-workspace-fullscreen"
        : state === "attached"
        ? "active-workspace-maximized"
        : "active-workspace-not-maximized",
    })
  }))
}

/** Hyprland event names that can change which windows are maximized on screen. */
export const ATTACHMENT_EVENTS: ReadonlySet<string> = new Set([
  "openwindow",
  "closewindow",
  "movewindow",
  "movewindowv2",
  "fullscreen",
  "workspace",
  "workspacev2",
  "focusedmon",
  "monitoradded",
  "monitorremoved",
  "changefloatingmode",
])

/**
 * Events are treated as triggers for an authoritative re-read, never as the
 * state itself. `fullscreen` in particular carries only a boolean and names no
 * monitor, so it cannot be applied directly.
 */
export function affectsAttachment(eventName: string): boolean {
  return ATTACHMENT_EVENTS.has(eventName)
}
