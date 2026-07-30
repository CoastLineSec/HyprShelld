import type {
  BarAttachment,
  BarCorners,
  BarGeometryFailure,
  BarMargins,
  BarRect,
  PanelOrientation,
} from "./geometry.ts"
import type { MonitorAttachmentReason } from "../services/hyprland/monitorAttachment.ts"
import type {
  DashPanelId,
  DashPanelEdge,
  DashPanelMonitorTarget,
} from "../dash/types.ts"
import type {
  PanelFluidGlassPolicy,
} from "../surfaces/fluidGlassPolicy.ts"

export interface BarWorkspaceView {
  readonly available: boolean
  readonly id: number | null
  readonly name: string
  readonly text: string
}

export interface BarClockView {
  readonly available: boolean
  readonly text: string
  readonly vertical: Readonly<{
    readonly weekday: string
    readonly month: string
    readonly day: string
    readonly time: string
    readonly dayPeriod: string
  }>
}

export interface BarTransitionStatus {
  readonly state: "settled" | "preparing" | "active"
  readonly transitionId: string | null
  readonly coordinateSpace: "surface-local" | "output-local" | null
  readonly source: Readonly<{ rect: BarRect; radius: number }> | null
  readonly current: Readonly<{ rect: BarRect; radius: number }> | null
  readonly destination: Readonly<{ rect: BarRect; radius: number }> | null
  readonly durationMs: number | null
  readonly envelopeExtent: number
  readonly exclusiveZone: number
  readonly reducedMotion: boolean
}

export interface BarGeometryStatus {
  readonly edge: DashPanelEdge
  readonly orientation: PanelOrientation
  readonly anchors: readonly DashPanelEdge[]
  readonly margins: BarMargins
  readonly thickness: number
  readonly primarySpan: number
  readonly visibleSpan: number
  readonly reservedExtent: number
  readonly envelopeExtent: number
  readonly monitorRect: BarRect
  readonly surfaceRect: BarRect
  readonly cornerRadii: BarCorners
  readonly fluidGlassShape: "rounded-rect" | "compound"
}

export interface BarOutputStatus {
  readonly panelId: DashPanelId
  readonly displayName: string
  readonly instanceId: string
  readonly monitor: string
  readonly outputId: string
  readonly connector: string
  readonly namespace: string
  readonly targetId: string
  readonly presentation: "neutral" | "glass"
  readonly fluidGlass: PanelFluidGlassPolicy
  readonly workspace: BarWorkspaceView
  readonly attachment: BarAttachment
  readonly attachmentReason: MonitorAttachmentReason
  readonly edge: DashPanelEdge
  readonly orientation: PanelOrientation
  readonly recreation: "settled" | "retiring" | "creating"
  readonly transition: BarTransitionStatus
  readonly resolvedFloatingGeometry: Readonly<{
    state: "resolved" | "unavailable"
    reason: BarGeometryFailure | null
    geometry: BarGeometryStatus | null
  }>
  readonly attachedGeometry: BarGeometryStatus | null
  readonly geometry: BarGeometryStatus | null
}

export interface DashPanelStatus {
  readonly id: DashPanelId
  readonly displayName: string
  readonly enabled: boolean
  readonly fluidGlassEnabled: boolean
  readonly globalFluidGlassEnabled: boolean
  readonly fluidGlassEligible: boolean
  readonly edge: DashPanelEdge
  readonly orientation: PanelOrientation
  readonly monitorTarget: Readonly<{
    mode: DashPanelMonitorTarget["mode"]
    configuredConnectors: readonly string[]
    resolvedConnectors: readonly string[]
    unresolvedConnectors: readonly string[]
  }>
  readonly floatingGeometry: Readonly<{
    margins: BarMargins
    roundness: number
  }>
  readonly runtimeInstanceIds: readonly string[]
}

export interface BarStatus {
  readonly count: number
  readonly glass: number
  readonly neutral: number
  readonly panels: readonly DashPanelStatus[]
  readonly clock: BarClockView
  readonly outputs: readonly BarOutputStatus[]
}
