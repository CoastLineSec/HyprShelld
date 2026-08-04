import type { ConfigLoadResult } from "../config/types.ts"

export interface ShellLifecycleHooks {
  loadConfiguration(): Promise<ConfigLoadResult>
  configurationLoaded(result: ConfigLoadResult): void
  startColors?(result: ConfigLoadResult): Promise<void>
  stopColors?(): Promise<void>
  startThemes?(result: ConfigLoadResult): Promise<void>
  stopThemes?(): Promise<void>
  startSurfaces(result: ConfigLoadResult): Promise<void>
  stopSurfaces(): Promise<void>
}

export class ShellLifecycle {
  private readonly hooks: ShellLifecycleHooks
  private state: "idle" | "starting" | "running" | "failed" | "stopping" = "idle"
  private startPromise: Promise<ConfigLoadResult> | null = null
  private stopPromise: Promise<void> | null = null
  private surfacesStarted = false
  private colorsStarted = false
  private themesStarted = false

  constructor(hooks: ShellLifecycleHooks) {
    this.hooks = hooks
  }

  get started(): boolean {
    return this.state === "running"
  }

  async start(): Promise<ConfigLoadResult> {
    if (this.state !== "idle") {
      throw new Error("Shell lifecycle is already starting or running")
    }
    this.state = "starting"
    this.startPromise = this.startOnce()
    try {
      return await this.startPromise
    } catch (error) {
      this.state = "failed"
      throw error
    } finally {
      this.startPromise = null
    }
  }

  async stop(): Promise<void> {
    if (this.stopPromise) {
      return this.stopPromise
    }
    this.stopPromise = this.stopOnce()
    try {
      await this.stopPromise
    } finally {
      this.stopPromise = null
    }
  }

  private async startOnce(): Promise<ConfigLoadResult> {
    const configuration = await this.hooks.loadConfiguration()
    this.hooks.configurationLoaded(configuration)
    if (this.hooks.startColors) {
      this.colorsStarted = true
      await this.hooks.startColors(configuration)
    }
    if (this.hooks.startThemes) {
      this.themesStarted = true
      await this.hooks.startThemes(configuration)
    }
    // Ownership is claimed before the call so a partial start is still unwound.
    this.surfacesStarted = true
    await this.hooks.startSurfaces(configuration)
    this.state = "running"
    return configuration
  }

  private async stopOnce(): Promise<void> {
    if (this.state === "starting") {
      try {
        await this.startPromise
      } catch {
        // Partial startup is unwound below using the ownership flag.
      }
    }
    if (this.state !== "running" && this.state !== "failed") {
      return
    }
    this.state = "stopping"
    let firstError: unknown = null
    try {
      if (this.surfacesStarted) {
        try {
          await this.hooks.stopSurfaces()
        } catch (error) {
          firstError ??= error
        }
      }
      if (this.themesStarted && this.hooks.stopThemes) {
        try {
          await this.hooks.stopThemes()
        } catch (error) {
          firstError ??= error
        }
      }
      if (this.colorsStarted && this.hooks.stopColors) {
        try {
          await this.hooks.stopColors()
        } catch (error) {
          firstError ??= error
        }
      }
    } finally {
      this.surfacesStarted = false
      this.colorsStarted = false
      this.themesStarted = false
      this.state = "idle"
    }
    if (firstError !== null) throw firstError
  }
}
