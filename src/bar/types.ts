import type {
  BarAttachment,
  BarCorners,
  BarMargins,
  BarRect,
} from "./geometry.ts"
import type { MonitorAttachmentReason } from "../services/hyprland/monitorAttachment.ts"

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
  readonly clock: BarClockView
  readonly outputs: readonly BarOutputStatus[]
}
