import type { WritableConfigFileSystem } from "../config/types.ts"
import { builtinPalette, isBuiltinPaletteId } from "./catalog.ts"
import type { ColorsServiceStatus } from "./types.ts"

interface PersistedColorsState {
  readonly formatVersion: 1
  readonly serviceGeneration: number
  readonly paletteId: `builtin:${string}`
  readonly generationFingerprint: string
}

export interface ColorsStateStore {
  load(): Promise<ColorsServiceStatus | null>
  save(status: ColorsServiceStatus): Promise<void>
}

export interface ColorsStateEnvironment {
  readonly XDG_STATE_HOME?: string
  readonly HOME?: string
}

export function resolveColorsStatePath(environment: ColorsStateEnvironment): string {
  const xdg = environment.XDG_STATE_HOME?.trim()
  if (xdg) return `${xdg.replace(/\/+$/, "")}/hyprshelld/colors.json`
  const home = environment.HOME?.trim()
  if (!home) throw new Error("HOME is unavailable and XDG_STATE_HOME is not set")
  return `${home.replace(/\/+$/, "")}/.local/state/hyprshelld/colors.json`
}

export class FileColorsStateStore implements ColorsStateStore {
  private readonly path: string
  private readonly fileSystem: WritableConfigFileSystem

  constructor(
    path: string,
    fileSystem: WritableConfigFileSystem,
  ) {
    this.path = path
    this.fileSystem = fileSystem
  }

  async load(): Promise<ColorsServiceStatus | null> {
    const read = await this.fileSystem.readText(this.path)
    if (read.status !== "found") return null
    let parsed: unknown
    try {
      parsed = JSON.parse(read.content)
    } catch {
      return null
    }
    if (typeof parsed !== "object" || parsed === null || Array.isArray(parsed)) {
      return null
    }
    const value = parsed as Record<string, unknown>
    if (
      value.formatVersion !== 1 ||
      typeof value.serviceGeneration !== "number" ||
      !Number.isSafeInteger(value.serviceGeneration) ||
      value.serviceGeneration < 1 ||
      typeof value.paletteId !== "string" ||
      !value.paletteId.startsWith("builtin:")
    ) return null
    const id = value.paletteId.slice("builtin:".length)
    if (!isBuiltinPaletteId(id)) return null
    const bundle = builtinPalette(id)
    if (value.generationFingerprint !== bundle.generationFingerprint) return null
    return Object.freeze({
      state: "retained" as const,
      source: Object.freeze({ kind: "builtin" as const, id }),
      snapshot: Object.freeze({
        serviceGeneration: value.serviceGeneration,
        bundle,
      }),
      darkValid: true,
      lightValid: true,
      fallbackReason: "last-known-good",
      lastErrorCode: null,
    })
  }

  async save(status: ColorsServiceStatus): Promise<void> {
    const snapshot = status.snapshot
    if (!snapshot || !status.darkValid || !status.lightValid) return
    const state: PersistedColorsState = {
      formatVersion: 1,
      serviceGeneration: snapshot.serviceGeneration,
      paletteId: snapshot.bundle.paletteId,
      generationFingerprint: snapshot.bundle.generationFingerprint,
    }
    const result = await this.fileSystem.writeTextAtomically(
      this.path,
      `${JSON.stringify(state, null, 2)}\n`,
    )
    if (result.status === "error") throw new Error(result.message)
  }
}
