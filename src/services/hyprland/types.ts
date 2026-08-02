import type {
  HyprlandClientState,
  MonitorAttachmentStatus,
} from "./monitorAttachment.ts"

export interface ActiveWorkspace {
  readonly id: number
  readonly name: string
  readonly monitor: string
}

export interface MonitorWorkspace extends ActiveWorkspace {
  readonly focused: boolean
}

export type HyprlandFailureCode =
  | "missing-executable"
  | "command-failed"
  | "timeout"
  | "cancelled"
  | "invalid-json"
  | "invalid-response"

export type HyprlandResult<T> =
  /** `skipped` counts entries dropped for having an unexpected shape. */
  | Readonly<{ ok: true; value: T; skipped?: number }>
  | Readonly<{
      ok: false
      code: HyprlandFailureCode
      message: string
    }>

export interface HyprlandStatus {
  readonly available: boolean
  readonly activeWorkspace: ActiveWorkspace | null
  readonly workspaces: readonly MonitorWorkspace[]
  readonly attachments: readonly MonitorAttachmentStatus[]
  readonly failure: Readonly<{
    code: HyprlandFailureCode
    message: string
  }> | null
}

export type { HyprlandClientState }
