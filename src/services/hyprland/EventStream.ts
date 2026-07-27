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

const EVENT_SEPARATOR = ">>"
const FLUID_GLASS_EVENTS = new Set(["hyprfluidglass", "hgsglass"])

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
      return [{
        kind: "fluid-glass-uncertain",
        reason: "buffer-limit",
      }]
    }

    const notifications: HyprlandEventNotification[] = []
    let newline = this.buffered.indexOf("\n")
    while (newline >= 0) {
      const line = this.buffered.slice(0, newline).replace(/\r$/, "")
      this.buffered = this.buffered.slice(newline + 1)
      const parsed = this.parseLine(line)
      if (parsed) notifications.push(parsed)
      newline = this.buffered.indexOf("\n")
    }
    return notifications
  }

  reset(): void {
    this.buffered = ""
  }

  private parseLine(line: string): HyprlandEventNotification | null {
    const separator = line.indexOf(EVENT_SEPARATOR)
    if (separator < 0) {
      return FLUID_GLASS_EVENTS.has(line.trim())
        ? {
            kind: "fluid-glass-uncertain",
            reason: "malformed-relevant-event",
          }
        : null
    }
    const name = line.slice(0, separator)
    if (!FLUID_GLASS_EVENTS.has(name)) return null
    const payload = line.slice(separator + EVENT_SEPARATOR.length)
    let parsed: Record<string, unknown>
    try {
      const value: unknown = JSON.parse(payload)
      if (typeof value !== "object" || value === null || Array.isArray(value)) {
        throw new Error("event payload is not an object")
      }
      parsed = value as Record<string, unknown>
    } catch {
      return {
        kind: "fluid-glass-uncertain",
        reason: "malformed-relevant-event",
      }
    }
    return {
      kind: "fluid-glass",
      source: name as "hyprfluidglass" | "hgsglass",
      signal:
        parsed.kind === "farewell" || parsed.pluginLoaded === false
          ? "farewell"
          : parsed.event === "target.readiness" || parsed.kind === "readiness"
            ? "readiness"
            : "liveness",
    }
  }
}
