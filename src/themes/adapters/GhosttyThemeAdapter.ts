import type { CommandRunner } from "../../services/process/CommandRunner.ts"
import { themeFingerprint } from "../stylesheet.ts"
import type { ThemeTargetStatus } from "../types.ts"
import type {
  ThemeTargetAdapter,
  ThemeTargetFileSystem,
  ThemeTargetReloadResult,
  ThemeTargetRequest,
} from "./types.ts"

const MANAGED_START = "# HyprShelld managed theme: begin"
const MANAGED_END = "# HyprShelld managed theme: end"
const MANAGED_INCLUDE = "config-file = ?hyprshelld/theme.conf"
const MANAGED_BLOCK = `${MANAGED_START}\n${MANAGED_INCLUDE}\n${MANAGED_END}`
const HEX = /^#[0-9A-Fa-f]{6}$/
const GHOSTTY_UNIT = "app-com.mitchellh.ghostty.service"

export interface GhosttyThemePaths {
  readonly preferredConfig: string
  readonly legacyConfig: string
  readonly managedConfig: string
  readonly managedTheme: string
}

export interface GhosttyThemeAdapterOptions {
  readonly fileSystem: ThemeTargetFileSystem
  readonly paths: GhosttyThemePaths
  readonly detected: () => boolean
  readonly reload: () => Promise<ThemeTargetReloadResult>
}

interface ConfigDocument {
  readonly path: string
  readonly content: string | null
}

type ManagedBlockState = "absent" | "present" | "conflict"

function count(text: string, value: string): number {
  let found = 0
  let offset = 0
  while ((offset = text.indexOf(value, offset)) !== -1) {
    found += 1
    offset += value.length
  }
  return found
}

function managedBlockState(content: string): ManagedBlockState {
  const starts = count(content, MANAGED_START)
  const ends = count(content, MANAGED_END)
  if (starts === 0 && ends === 0) return "absent"
  if (starts !== 1 || ends !== 1) return "conflict"
  const start = content.indexOf(MANAGED_START)
  const end = content.indexOf(MANAGED_END, start)
  if (end < start) return "conflict"
  return content.slice(start, end + MANAGED_END.length) === MANAGED_BLOCK
    ? "present"
    : "conflict"
}

export function addGhosttyManagedBlock(content: string): string | null {
  const state = managedBlockState(content)
  if (state === "conflict") return null
  if (state === "present") return content
  if (content.length === 0) return `${MANAGED_BLOCK}\n`
  const separator = content.endsWith("\n") ? "\n" : "\n\n"
  return `${content}${separator}${MANAGED_BLOCK}\n`
}

export function removeGhosttyManagedBlock(content: string): string | null {
  const state = managedBlockState(content)
  if (state === "conflict") return null
  if (state === "absent") return content
  const start = content.indexOf(MANAGED_START)
  const end = content.indexOf(MANAGED_END, start) + MANAGED_END.length
  let before = content.slice(0, start)
  let after = content.slice(end)
  if (before.endsWith("\n") && after.startsWith("\n")) {
    after = after.slice(1)
  }
  if (before.endsWith("\n\n") && after.length === 0) {
    before = before.slice(0, -1)
  }
  return `${before}${after}`
}

function line(name: string, value: string): string {
  if (!HEX.test(value)) throw new Error(`Invalid color for ${name}`)
  return `${name} = ${value.toUpperCase()}`
}

function paletteLine(index: number, value: string): string {
  if (!HEX.test(value)) throw new Error(`Invalid color for palette ${index}`)
  return `palette = ${index}=${value.toUpperCase()}`
}

export function ghosttyTheme(request: ThemeTargetRequest): string {
  if (!request.colors || !request.terminal) {
    throw new Error("A complete palette is required")
  }
  const { colors, terminal } = request
  const lines = [
    line("background", colors.canvas),
    line("foreground", colors.onCanvas),
    line("cursor-color", colors.accent),
    line("cursor-text", colors.onAccent),
    line("selection-background", colors.accentContainer),
    line("selection-foreground", colors.onAccentContainer),
    ...terminal.colors.map((color, index) => paletteLine(index, color)),
  ]
  return `${lines.join("\n")}\n`
}

export function validateGhosttyTheme(content: string): boolean {
  const lines = content.trimEnd().split("\n")
  if (lines.length !== 22) return false
  const scalar = new Set([
    "background",
    "foreground",
    "cursor-color",
    "cursor-text",
    "selection-background",
    "selection-foreground",
  ])
  const seen = new Set<string>()
  const palette = new Set<number>()
  for (const entry of lines) {
    const scalarMatch = /^([a-z-]+)\s*=\s*(#[0-9A-F]{6})$/.exec(entry)
    if (scalarMatch && scalar.has(scalarMatch[1])) {
      const key = scalarMatch[1]
      if (seen.has(key)) return false
      seen.add(key)
      continue
    }
    const paletteMatch = /^palette\s*=\s*([0-9]|1[0-5])=(#[0-9A-F]{6})$/.exec(entry)
    if (!paletteMatch) return false
    const index = Number.parseInt(paletteMatch[1], 10)
    if (palette.has(index)) return false
    palette.add(index)
  }
  return seen.size === scalar.size && palette.size === 16
}

function status(input: Readonly<{
  request: ThemeTargetRequest
  effectiveMode: "default" | "colors"
  state: ThemeTargetStatus["state"]
  detected: boolean
  generationFingerprint?: string | null
  reload?: ThemeTargetStatus["reload"]
  fallbackReason?: ThemeTargetStatus["fallbackReason"]
}>): ThemeTargetStatus {
  return Object.freeze({
    id: "ghostty" as const,
    requestedMode: input.request.requestedMode,
    effectiveMode: input.effectiveMode,
    state: input.state,
    detected: input.detected,
    generationFingerprint: input.generationFingerprint ?? null,
    reload: input.reload ?? "not-requested",
    fallbackReason: input.fallbackReason ?? null,
  })
}

async function readDocument(
  fileSystem: ThemeTargetFileSystem,
  path: string,
): Promise<ConfigDocument | null> {
  const result = await fileSystem.readText(path)
  if (result.status === "error") return null
  return { path, content: result.status === "found" ? result.content : null }
}

async function writeIfChanged(
  fileSystem: ThemeTargetFileSystem,
  path: string,
  current: string | null,
  content: string,
): Promise<"unchanged" | "written" | "failed"> {
  if (current === content) return "unchanged"
  const result = await fileSystem.writeTextAtomically(path, content)
  return result.status === "written" ? "written" : "failed"
}

async function restoreFile(
  fileSystem: ThemeTargetFileSystem,
  path: string,
  previous: Awaited<ReturnType<ThemeTargetFileSystem["readText"]>>,
): Promise<boolean> {
  if (previous.status === "error") return false
  if (previous.status === "found") {
    return (await fileSystem.writeTextAtomically(path, previous.content)).status ===
      "written"
  }
  return (await fileSystem.deleteFile(path)).status !== "error"
}

export class GhosttyThemeAdapter implements ThemeTargetAdapter {
  readonly id = "ghostty" as const
  private readonly fileSystem: ThemeTargetFileSystem
  private readonly paths: GhosttyThemePaths
  private readonly detected: () => boolean
  private readonly reload: () => Promise<ThemeTargetReloadResult>

  constructor(options: GhosttyThemeAdapterOptions) {
    this.fileSystem = options.fileSystem
    this.paths = options.paths
    this.detected = options.detected
    this.reload = options.reload
  }

  async apply(request: ThemeTargetRequest): Promise<ThemeTargetStatus> {
    const detected = this.detected()
    const preferred = await readDocument(this.fileSystem, this.paths.preferredConfig)
    const legacy = await readDocument(this.fileSystem, this.paths.legacyConfig)
    if (!preferred || !legacy) {
      return status({
        request,
        effectiveMode: "default",
        state: "failed",
        detected,
        fallbackReason: "read-failed",
      })
    }

    const requestedColors = request.themeEnabled && request.requestedMode === "colors"
    if (!requestedColors) {
      return this.restore(request, detected, [preferred, legacy])
    }
    if (!detected) {
      return status({
        request,
        effectiveMode: "default",
        state: "unavailable",
        detected,
        fallbackReason: "target-unavailable",
      })
    }
    if ([preferred, legacy].some(({ content }) =>
      content !== null && managedBlockState(content) === "conflict"
    )) {
      return status({
        request,
        effectiveMode: "default",
        state: "failed",
        detected,
        fallbackReason: "configuration-conflict",
      })
    }
    if (!request.colors || !request.terminal || !request.generationFingerprint) {
      const oldTheme = await this.fileSystem.readText(this.paths.managedTheme)
      const oldManaged = await this.fileSystem.readText(this.paths.managedConfig)
      if (oldTheme.status === "error" || oldManaged.status === "error") {
        return status({
          request,
          effectiveMode: "default",
          state: "failed",
          detected,
          fallbackReason: "read-failed",
        })
      }
      const retained = [preferred, legacy].some(({ content }) =>
        content !== null && managedBlockState(content) === "present"
      ) && oldManaged.status === "found" &&
        oldManaged.content === "theme = hyprshelld\n" &&
        oldTheme.status === "found" && validateGhosttyTheme(oldTheme.content)
      return status({
        request,
        effectiveMode: retained ? "colors" : "default",
        state: retained ? "retained" : "unavailable",
        detected,
        fallbackReason: "palette-unavailable",
      })
    }

    // Ghostty loads config.ghostty before the legacy config file. The last
    // existing file is therefore the only safe activation point.
    const activation = legacy.content !== null ? legacy : preferred
    const activated = addGhosttyManagedBlock(activation.content ?? "")
    if (activated === null) {
      return status({
        request,
        effectiveMode: "default",
        state: "failed",
        detected,
        fallbackReason: "configuration-conflict",
      })
    }

    const theme = ghosttyTheme(request)
    if (!validateGhosttyTheme(theme)) {
      return status({
        request,
        effectiveMode: "default",
        state: "failed",
        detected,
        fallbackReason: "write-failed",
      })
    }
    const generation = themeFingerprint([
      request.paletteId ?? "unknown",
      request.variant,
      request.generationFingerprint,
      theme,
    ])
    const oldTheme = await this.fileSystem.readText(this.paths.managedTheme)
    const oldManaged = await this.fileSystem.readText(this.paths.managedConfig)
    if (oldTheme.status === "error" || oldManaged.status === "error") {
      return status({
        request,
        effectiveMode: "default",
        state: "failed",
        detected,
        fallbackReason: "read-failed",
      })
    }
    const themeWrite = await writeIfChanged(
      this.fileSystem,
      this.paths.managedTheme,
      oldTheme.status === "found" ? oldTheme.content : null,
      theme,
    )
    if (themeWrite === "failed") {
      return status({
        request,
        effectiveMode: "default",
        state: "failed",
        detected,
        fallbackReason: "write-failed",
      })
    }
    const managedContent = "theme = hyprshelld\n"
    const managedWrite = await writeIfChanged(
      this.fileSystem,
      this.paths.managedConfig,
      oldManaged.status === "found" ? oldManaged.content : null,
      managedContent,
    )
    if (managedWrite === "failed") {
      const rolledBack = themeWrite !== "written" || await restoreFile(
        this.fileSystem,
        this.paths.managedTheme,
        oldTheme,
      )
      return status({
        request,
        effectiveMode: "default",
        state: "failed",
        detected,
        fallbackReason: rolledBack ? "write-failed" : "cleanup-failed",
      })
    }
    const activationWrite = await writeIfChanged(
      this.fileSystem,
      activation.path,
      activation.content,
      activated,
    )
    if (activationWrite === "failed") {
      const [themeRolledBack, configRolledBack] = await Promise.all([
        themeWrite !== "written"
          ? Promise.resolve(true)
          : restoreFile(this.fileSystem, this.paths.managedTheme, oldTheme),
        managedWrite !== "written"
          ? Promise.resolve(true)
          : restoreFile(this.fileSystem, this.paths.managedConfig, oldManaged),
      ])
      return status({
        request,
        effectiveMode: "default",
        state: "failed",
        detected,
        fallbackReason: themeRolledBack && configRolledBack
          ? "write-failed"
          : "cleanup-failed",
      })
    }

    let staleChanged = false
    const stale = activation.path === preferred.path ? legacy : preferred
    if (stale.content !== null && managedBlockState(stale.content) === "present") {
      const cleaned = removeGhosttyManagedBlock(stale.content)
      if (cleaned === null) {
        return status({
          request,
          effectiveMode: "colors",
          state: "failed",
          detected,
          generationFingerprint: generation,
          fallbackReason: "configuration-conflict",
        })
      }
      const cleanedResult = cleaned.trim().length === 0
        ? await this.fileSystem.deleteFile(stale.path)
        : await this.fileSystem.writeTextAtomically(stale.path, cleaned)
      if (cleanedResult.status === "error") {
        return status({
          request,
          effectiveMode: "colors",
          state: "failed",
          detected,
          generationFingerprint: generation,
          fallbackReason: "cleanup-failed",
        })
      }
      staleChanged = true
    }

    const changed = themeWrite === "written" || managedWrite === "written" ||
      activationWrite === "written" || staleChanged
    if (!changed) {
      return status({
        request,
        effectiveMode: "colors",
        state: "applied",
        detected,
        generationFingerprint: generation,
      })
    }
    const reload = await this.reload()
    return status({
      request,
      effectiveMode: "colors",
      state: reload === "failed" ? "failed" : "applied",
      detected,
      generationFingerprint: generation,
      reload,
      fallbackReason: reload === "failed" ? "reload-failed" : null,
    })
  }

  private async restore(
    request: ThemeTargetRequest,
    detected: boolean,
    documents: readonly ConfigDocument[],
  ): Promise<ThemeTargetStatus> {
    if (documents.some(({ content }) =>
      content !== null && managedBlockState(content) === "conflict"
    )) {
      return status({
        request,
        effectiveMode: "colors",
        state: "failed",
        detected,
        fallbackReason: "configuration-conflict",
      })
    }
    const changes: ReadonlyArray<Readonly<{
      document: ConfigDocument
      restored: string
    }>> = documents.flatMap((document) => {
      if (
        document.content === null ||
        managedBlockState(document.content) === "absent"
      ) return []
      return [{
        document,
        restored: removeGhosttyManagedBlock(document.content) ?? "",
      }]
    })

    let changed = false
    const managedDelete = await this.fileSystem.deleteFile(
      this.paths.managedConfig,
    )
    const themeDelete = await this.fileSystem.deleteFile(this.paths.managedTheme)
    if (managedDelete.status === "error" || themeDelete.status === "error") {
      return status({
        request,
        effectiveMode: "default",
        state: "failed",
        detected,
        fallbackReason: "cleanup-failed",
      })
    }
    changed ||= managedDelete.status === "deleted" ||
      themeDelete.status === "deleted"

    for (const { document, restored } of changes) {
      const result = restored.trim().length === 0
        ? await this.fileSystem.deleteFile(document.path)
        : await this.fileSystem.writeTextAtomically(document.path, restored)
      if (result.status === "error") {
        return status({
          request,
          effectiveMode: "default",
          state: "failed",
          detected,
          fallbackReason: "cleanup-failed",
        })
      }
      changed = true
    }
    if (!changed || !detected) {
      return status({
        request,
        effectiveMode: "default",
        state: "default",
        detected,
        fallbackReason: request.themeEnabled ? "app-default" : "theme-disabled",
      })
    }
    const reload = await this.reload()
    return status({
      request,
      effectiveMode: "default",
      state: reload === "failed" ? "failed" : "default",
      detected,
      reload,
      fallbackReason: reload === "failed"
        ? "reload-failed"
        : request.themeEnabled ? "app-default" : "theme-disabled",
    })
  }
}

export async function reloadGhostty(
  runner: CommandRunner,
): Promise<ThemeTargetReloadResult> {
  const active = await runner.run(
    ["systemctl", "--user", "is-active", GHOSTTY_UNIT],
    { timeoutMs: 2_000 },
  )
  if (!active.ok) {
    if (active.kind === "missing-executable") return "unavailable"
    return active.kind === "nonzero-exit" ? "not-running" : "failed"
  }
  const reloaded = await runner.run(
    ["systemctl", "--user", "reload", GHOSTTY_UNIT],
    { timeoutMs: 2_000 },
  )
  if (reloaded.ok) return "reloaded"
  return reloaded.kind === "missing-executable" ? "unavailable" : "failed"
}

export function resolveGhosttyThemePaths(
  environment: Readonly<{ XDG_CONFIG_HOME?: string; HOME?: string }>,
): GhosttyThemePaths {
  const base = environment.XDG_CONFIG_HOME?.replace(/\/+$/, "") ||
    (environment.HOME ? `${environment.HOME.replace(/\/+$/, "")}/.config` : null)
  if (!base) throw new Error("HOME is unavailable")
  const root = `${base}/ghostty`
  return Object.freeze({
    preferredConfig: `${root}/config.ghostty`,
    legacyConfig: `${root}/config`,
    managedConfig: `${root}/hyprshelld/theme.conf`,
    managedTheme: `${root}/themes/hyprshelld`,
  })
}
