import type {
  BarAttachment,
  BarCorners,
  BarMargins,
  BarRect,
} from "./geometry.ts"
import type { MonitorAttachmentReason } from "../services/hyprland/monitorAttachment.ts"
import type {
  DashPanelDefinition,
  DashPanelId,
} from "../dash/types.ts"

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
  readonly workspace: BarWorkspaceView
  readonly attachment: BarAttachment
  readonly attachmentReason: MonitorAttachmentReason
  readonly geometry: Readonly<{
    margins: BarMargins
    barHeight: number
    reservedHeight: number
    materialRect: BarRect
    cornerRadii: BarCorners
    fluidGlassShape: "rounded-rect" | "compound"
  }> | null
}

export interface BarStatus {
  readonly count: number
  readonly glass: number
  readonly neutral: number
  readonly panels: readonly DashPanelDefinition[]
  readonly clock: BarClockView
  readonly outputs: readonly BarOutputStatus[]
}
