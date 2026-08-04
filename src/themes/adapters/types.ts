import type {
  ApplicationThemeMode,
  ThemeTargetStatus,
  ThemeVariant,
} from "../types.ts"
import type {
  SemanticColorScheme,
  TerminalPalette,
} from "../../colors/types.ts"
import type { ConfigReadResult, ConfigWriteResult } from "../../config/types.ts"

export type ThemeTargetDeleteResult =
  | Readonly<{ status: "deleted" | "missing" }>
  | Readonly<{ status: "error"; message: string }>

export interface ThemeTargetFileSystem {
  readText(path: string): Promise<ConfigReadResult>
  writeTextAtomically(path: string, content: string): Promise<ConfigWriteResult>
  deleteFile(path: string): Promise<ThemeTargetDeleteResult>
}

export type ThemeTargetReloadResult =
  | "reloaded"
  | "not-running"
  | "unavailable"
  | "failed"

export interface ThemeTargetRequest {
  readonly themeEnabled: boolean
  readonly requestedMode: ApplicationThemeMode
  readonly variant: ThemeVariant
  readonly paletteId: string | null
  readonly generationFingerprint: string | null
  readonly colors: SemanticColorScheme | null
  readonly terminal: TerminalPalette | null
}

export interface ThemeTargetAdapter {
  readonly id: ThemeTargetStatus["id"]
  apply(request: ThemeTargetRequest): Promise<ThemeTargetStatus>
}
