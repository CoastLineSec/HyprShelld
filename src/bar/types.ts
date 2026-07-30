import type {
  BarAttachment,
  BarCorners,
  BarGeometryFailure,
  BarMargins,
  BarRect,
} from "./geometry.ts"
import type { MonitorAttachmentReason } from "../services/hyprland/monitorAttachment.ts"
import type {
  DashPanelId,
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
}

export interface BarTransitionStatus {
  readonly state: "settled" | "preparing" | "active"
  readonly transitionId: string | null
  readonly source: Readonly<{ rect: BarRect; radius: number }> | null
  readonly current: Readonly<{ rect: BarRect; radius: number }> | null
  readonly destination: Readonly<{ rect: BarRect; radius: number }> | null
  readonly durationMs: number | null
  readonly envelopeHeight: number
  readonly exclusiveZone: number
  readonly reducedMotion: boolean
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
  readonly transition: BarTransitionStatus
  readonly resolvedFloatingGeometry: Readonly<{
    state: "resolved" | "unavailable"
    reason: BarGeometryFailure | null
    geometry: Readonly<{
      margins: BarMargins
      barHeight: number
      reservedHeight: number
      materialRect: BarRect
      cornerRadii: BarCorners
      fluidGlassShape: "rounded-rect" | "compound"
    }> | null
  }>
  readonly attachedGeometry: Readonly<{
    margins: BarMargins
    barHeight: number
    reservedHeight: number
    materialRect: BarRect
    cornerRadii: BarCorners
    fluidGlassShape: "rounded-rect" | "compound"
  }> | null
  readonly geometry: Readonly<{
    margins: BarMargins
    barHeight: number
    reservedHeight: number
    materialRect: BarRect
    cornerRadii: BarCorners
    fluidGlassShape: "rounded-rect" | "compound"
  }> | null
}

export interface DashPanelStatus {
  readonly id: DashPanelId
  readonly displayName: string
  readonly enabled: boolean
  readonly fluidGlassEnabled: boolean
  readonly globalFluidGlassEnabled: boolean
  readonly fluidGlassEligible: boolean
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
