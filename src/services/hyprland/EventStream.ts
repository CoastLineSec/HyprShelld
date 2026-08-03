import { affectsAttachment } from "./monitorAttachment.ts"

export type HyprlandEventNotification =
  | Readonly<{
      kind: "fluid-glass"
      source: "hyprfluidglass" | "hgsglass"
      signal: "readiness" | "farewell" | "liveness"
    }>
  | Readonly<{
      kind: "fluid-glass-uncertain"
      reason: "malformed-relevant-event" | "buffer-limit"
    }>
  | Readonly<{
      kind: "workspace"
      signal:
        | "workspace-changed"
        | "workspace-renamed"
        | "focused-monitor-changed"
        | "monitors-changed"
    }>
  | Readonly<{
      kind: "workspace-uncertain"
      reason: "malformed-relevant-event" | "buffer-limit"
    }>
  | Readonly<{
      kind: "attachment"
      eventName: string
    }>
  | Readonly<{
      kind: "attachment-uncertain"
      reason: "malformed-relevant-event" | "buffer-limit"
    }>
  | Readonly<{
      kind: "config"
      signal: "reloaded"
    }>

const EVENT_SEPARATOR = ">>"
const FLUID_GLASS_EVENTS = new Set(["hyprfluidglass", "hgsglass"])
type WorkspaceSignal = Extract<
  HyprlandEventNotification,
  { kind: "workspace" }
>["signal"]
const WORKSPACE_EVENTS: ReadonlyMap<string, WorkspaceSignal> = new Map([
  ["workspace", "workspace-changed"],
  ["workspacev2", "workspace-changed"],
  ["renameworkspace", "workspace-renamed"],
  ["focusedmon", "focused-monitor-changed"],
  ["monitoradded", "monitors-changed"],
  ["monitoraddedv2", "monitors-changed"],
  ["monitorremoved", "monitors-changed"],
] as const)

export class HyprlandEventStream {
  private buffered = ""
  private readonly maximumBufferBytes: number

  constructor(maximumBufferBytes = 256 * 1024) {
    this.maximumBufferBytes = maximumBufferBytes
  }

  push(chunk: string): readonly HyprlandEventNotification[] {
    if (!chunk) return []
    this.buffered += chunk
    if (this.buffered.length > this.maximumBufferBytes) {
      this.buffered = ""
      return [
        {
          kind: "fluid-glass-uncertain",
          reason: "buffer-limit",
        },
        {
          kind: "workspace-uncertain",
          reason: "buffer-limit",
        },
        {
          kind: "attachment-uncertain",
          reason: "buffer-limit",
        },
      ]
    }

    const notifications: HyprlandEventNotification[] = []
    let newline = this.buffered.indexOf("\n")
    while (newline >= 0) {
      const line = this.buffered.slice(0, newline).replace(/\r$/, "")
      this.buffered = this.buffered.slice(newline + 1)
      notifications.push(...this.parseLine(line))
      newline = this.buffered.indexOf("\n")
    }
    return notifications
  }

  reset(): void {
    this.buffered = ""
  }

  private parseLine(line: string): readonly HyprlandEventNotification[] {
    const separator = line.indexOf(EVENT_SEPARATOR)
    if (separator < 0) {
      const name = line.trim()
      if (FLUID_GLASS_EVENTS.has(name)) {
        return [{
            kind: "fluid-glass-uncertain",
            reason: "malformed-relevant-event",
        }]
      }
      const uncertain: HyprlandEventNotification[] = []
      if (WORKSPACE_EVENTS.has(name)) {
        uncertain.push({
            kind: "workspace-uncertain",
            reason: "malformed-relevant-event",
        })
      }
      if (affectsAttachment(name)) {
        uncertain.push({
          kind: "attachment-uncertain",
          reason: "malformed-relevant-event",
        })
      }
      return uncertain
    }
    const name = line.slice(0, separator)
    const payload = line.slice(separator + EVENT_SEPARATOR.length)
    // A config reload re-asserts file state inside Hyprland, wiping any
    // runtime rules the shell pushed; consumers re-apply on this signal.
    if (name === "configreloaded") {
      return [{ kind: "config", signal: "reloaded" }]
    }
    const notifications: HyprlandEventNotification[] = []
    const workspaceSignal = WORKSPACE_EVENTS.get(name)
    if (workspaceSignal) {
      notifications.push(payload.length > 0
        ? { kind: "workspace", signal: workspaceSignal }
        : {
            kind: "workspace-uncertain",
            reason: "malformed-relevant-event",
        })
    }
    if (affectsAttachment(name)) {
      notifications.push(payload.length > 0
        ? { kind: "attachment", eventName: name }
        : {
            kind: "attachment-uncertain",
            reason: "malformed-relevant-event",
          })
    }
    if (notifications.length > 0) return notifications
    if (!FLUID_GLASS_EVENTS.has(name)) return []
    let parsed: Record<string, unknown>
    try {
      const value: unknown = JSON.parse(payload)
      if (typeof value !== "object" || value === null || Array.isArray(value)) {
        throw new Error("event payload is not an object")
      }
      parsed = value as Record<string, unknown>
    } catch {
      return [{
        kind: "fluid-glass-uncertain",
        reason: "malformed-relevant-event",
      }]
    }
    return [{
      kind: "fluid-glass",
      source: name as "hyprfluidglass" | "hgsglass",
      signal:
        parsed.kind === "farewell" || parsed.pluginLoaded === false
          ? "farewell"
          : parsed.event === "target.readiness" || parsed.kind === "readiness"
            ? "readiness"
            : "liveness",
    }]
  }
}
