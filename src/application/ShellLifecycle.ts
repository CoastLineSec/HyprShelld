import type { ConfigLoadResult } from "../config/types.ts"

export interface ShellLifecycleHooks {
  loadConfiguration(): Promise<ConfigLoadResult>
  configurationLoaded(result: ConfigLoadResult): void
  startHyprland(): Promise<void>
  startFluidGlass(result: ConfigLoadResult): Promise<void>
  startSurfaces(): void
  stopSurfaceTargetChanges(): void
  clearDesiredTargets(): Promise<void>
  stopFluidGlass(): Promise<void>
  stopHyprland(): void
  stopSurfaces(): void
}

export class ShellLifecycle {
  private readonly hooks: ShellLifecycleHooks
  private state: "idle" | "starting" | "running" | "failed" | "stopping" = "idle"
  private startPromise: Promise<ConfigLoadResult> | null = null
  private stopPromise: Promise<void> | null = null
  private hyprlandStarted = false
  private fluidGlassStarted = false
  private surfacesStarted = false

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
    this.hyprlandStarted = true
    await this.hooks.startHyprland()
    this.fluidGlassStarted = true
    await this.hooks.startFluidGlass(configuration)
    this.surfacesStarted = true
    this.hooks.startSurfaces()
    this.state = "running"
    return configuration
  }

  private async stopOnce(): Promise<void> {
    if (this.state === "starting") {
      try {
        await this.startPromise
      } catch {
        // Partial startup is unwound below using the ownership flags.
      }
    }
    if (this.state !== "running" && this.state !== "failed") {
      return
    }
    this.state = "stopping"
    let firstError: unknown = null
    const capture = (error: unknown): void => {
      firstError ??= error
    }
    try {
      if (this.surfacesStarted) {
        try { this.hooks.stopSurfaceTargetChanges() } catch (error) { capture(error) }
      }
      if (this.fluidGlassStarted) {
        try { await this.hooks.clearDesiredTargets() } catch (error) { capture(error) }
        try { await this.hooks.stopFluidGlass() } catch (error) { capture(error) }
      }
      if (this.hyprlandStarted) {
        try { this.hooks.stopHyprland() } catch (error) { capture(error) }
      }
      if (this.surfacesStarted) {
        try { this.hooks.stopSurfaces() } catch (error) { capture(error) }
      }
    } finally {
      this.hyprlandStarted = false
      this.fluidGlassStarted = false
      this.surfacesStarted = false
      this.state = "idle"
    }
    if (firstError !== null) throw firstError
  }
}
