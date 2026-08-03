import type { ShellSurfaceInstanceIdentity } from "../surfaces/surfaceIdentity.ts"

export const PRIMARY_DASH_PANEL_ID = "dash1" as const
export const DEFAULT_DASH_PANEL_NAME = "Dash Panel"

export type DashPanelId = `dash${number}`
export type DashPanelEdge = "top" | "bottom" | "left" | "right"

export type DashPanelMonitorTarget =
  | Readonly<{ mode: "all" }>
  | Readonly<{
      mode: "selected"
      connectors: readonly string[]
    }>

export interface DashPanelFloatingMargins {
  readonly top: number
  readonly right: number
  readonly bottom: number
  readonly left: number
}

export interface DashPanelFloatingGeometry {
  readonly margins: DashPanelFloatingMargins
  readonly roundness: number
}

/**
 * GTK margin and size requests use signed 32-bit integers. Capping each
 * vertical margin at half the available range keeps top + panel + bottom
 * representable before monitor-specific validation rejects unusable geometry.
 */
export const MAX_DASH_PANEL_FLOATING_MARGIN = 1_073_741_801

/** A 44px-tall panel can carry at most a 22px uniform corner radius. */
export const MAX_DASH_PANEL_ROUNDNESS = 22

export interface DashPanelDefinition {
  readonly id: DashPanelId
  readonly displayName: string
  readonly enabled: boolean
  /**
   * Whether a maximized workspace pulls this panel to its edge. Off, the
   * panel keeps its floating placement no matter what the windows do;
   * fullscreen still hides it either way.
   */
  readonly anchoring: boolean
  readonly edge: DashPanelEdge
  readonly fluidGlassEnabled: boolean
  readonly monitorTarget: DashPanelMonitorTarget
  readonly floatingGeometry: DashPanelFloatingGeometry
}

export interface DashPanelCollection {
  readonly nextOrdinal: number
  readonly panels: readonly DashPanelDefinition[]
}

export interface DashPanelInstanceIdentity extends ShellSurfaceInstanceIdentity {
  readonly panelId: DashPanelId
}

export const DEFAULT_DASH_PANEL_MONITOR_TARGET: DashPanelMonitorTarget =
  Object.freeze({ mode: "all" })

export const DEFAULT_DASH_PANEL_FLOATING_GEOMETRY: DashPanelFloatingGeometry =
  Object.freeze({
    margins: Object.freeze({
      top: 8,
      right: 12,
      bottom: 8,
      left: 12,
    }),
    roundness: 18,
  })

export const DEFAULT_DASH_PANEL: DashPanelDefinition = Object.freeze({
  id: PRIMARY_DASH_PANEL_ID,
  displayName: DEFAULT_DASH_PANEL_NAME,
  enabled: true,
  anchoring: true,
  edge: "top",
  fluidGlassEnabled: true,
  monitorTarget: DEFAULT_DASH_PANEL_MONITOR_TARGET,
  floatingGeometry: DEFAULT_DASH_PANEL_FLOATING_GEOMETRY,
})

export const DEFAULT_DASH_PANEL_COLLECTION: DashPanelCollection =
  Object.freeze({
    nextOrdinal: 2,
    panels: Object.freeze([DEFAULT_DASH_PANEL]),
  })
