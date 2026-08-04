// The one shape of `hyprshelld status`.
//
// Everything that serializes, asserts, documents, or consumes the status
// response shares this type: the serializer in requests.ts implements it, and
// Settings reads through it. A field added to a producer type appears here or
// nowhere — it cannot drift into the wire unnoticed, and a rename breaks every
// consumer at compile time instead of degrading a Settings page to "unknown".

import type { BarStatus } from "../bar/types.ts"
import type { FluidGlassStatus } from "../services/fluidglass/types.ts"
import type { ComponentHealth } from "../supervision/Component.ts"
import type { BuiltinColorSource, PaletteProvenance } from "../colors/types.ts"
import type {
  ApplicationThemeMode,
  ThemeFallbackReason,
  ThemePresentationState,
  ThemeTargetFallbackReason,
  ThemeTargetReloadState,
  ThemeTargetState,
  ThemeVariant,
} from "../themes/types.ts"

export interface StatusColors {
  readonly state: "published" | "retained" | "unavailable"
  readonly source: BuiltinColorSource
  readonly palette: Readonly<{
    serviceGeneration: number
    paletteId: string
    displayName: string
    origin: "builtin"
    generationFingerprint: string
    provenance: PaletteProvenance
  }> | null
  readonly darkValid: boolean
  readonly lightValid: boolean
  readonly fallbackReason: string | null
  readonly lastErrorCode: string | null
}

export interface StatusTheme {
  readonly state: ThemePresentationState
  readonly configured: Readonly<{
    enabled: boolean
    variant: ThemeVariant
    shell: Readonly<{ colors: boolean; fluidGlass: boolean }>
    applications: Readonly<{
      ghostty: Readonly<{ mode: ApplicationThemeMode }>
    }>
  }>
  readonly presentation: Readonly<{
    generation: number
    generationFingerprint: string
    variant: ThemeVariant
    paletteId: string | null
    fluidGlassEnabled: boolean
    fallbackReason: ThemeFallbackReason
  }>
  readonly targets: readonly Readonly<{
    id: "ghostty"
    requestedMode: ApplicationThemeMode
    effectiveMode: ApplicationThemeMode
    state: ThemeTargetState
    detected: boolean
    generationFingerprint: string | null
    reload: ThemeTargetReloadState
    fallbackReason: ThemeTargetFallbackReason
  }>[]
  readonly lastErrorCode: string | null
}

/**
 * The serialized Fluid Glass block: the service status with its error reduced
 * to the code alone. Messages can quote plugin responses, so they stay out of
 * the wire.
 */
export type StatusFluidGlass =
  Omit<FluidGlassStatus, "lastError"> & {
    readonly lastErrorCode: string | null
  }

export interface StatusWorkspace {
  readonly id: number
  readonly name: string
  readonly monitor: string
}

export interface StatusMonitorWorkspace extends StatusWorkspace {
  readonly focused: boolean
}

export interface StatusAttachment {
  readonly monitor: string
  readonly activeWorkspaceId: number
  readonly attachment: "floating" | "attached"
  readonly workspaceState: "normal" | "maximized" | "fullscreen"
  readonly reason:
    | "active-workspace-maximized"
    | "active-workspace-fullscreen"
    | "active-workspace-not-maximized"
}

export interface StatusHyprland {
  readonly available: boolean
  readonly activeWorkspace: StatusWorkspace | null
  readonly workspaces: readonly StatusMonitorWorkspace[]
  readonly attachments: readonly StatusAttachment[]
}

export interface StatusResponse {
  readonly applicationId: string
  readonly configuration: Readonly<{
    path: string | null
    validity: string
  }>
  readonly fluidGlass: StatusFluidGlass
  readonly hyprland: StatusHyprland
  readonly running: boolean
  readonly components: readonly ComponentHealth[]
  readonly colors: StatusColors | null
  readonly theme: StatusTheme | null
  readonly bars: BarStatus
}
