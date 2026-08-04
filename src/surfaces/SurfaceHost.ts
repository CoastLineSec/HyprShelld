import type Gdk from "gi://Gdk?version=4.0"
import type Gtk from "gi://Gtk?version=4.0"

import type { BarStatus } from "../bar/types.ts"
import type { AnimationsConfig, FluidGlassConfig } from "../config/types.ts"
import { DEFAULT_DASH_PANEL, type DashPanelDefinition } from "../dash/types.ts"
import type { DiagnosticService } from "../diagnostics/DiagnosticService.ts"
import {
  AGS_MONOTONIC_CLOCK,
  AgsScheduler,
} from "../services/fluidglass/AgsScheduler.ts"
import { FluidGlassClient } from "../services/fluidglass/FluidGlassClient.ts"
import { FluidGlassService } from "../services/fluidglass/FluidGlassService.ts"
import { HyprctlFluidGlassTransport } from "../services/fluidglass/transport.ts"
import type { FluidGlassStatus } from "../services/fluidglass/types.ts"
import { DashLayerAnimations } from "../services/hyprland/DashLayerAnimations.ts"
import { GioEventConnector } from "../services/hyprland/GioEventConnector.ts"
import { HyprlandClient } from "../services/hyprland/HyprlandClient.ts"
import { HyprlandEventMonitor } from "../services/hyprland/HyprlandEventMonitor.ts"
import { HyprlandService } from "../services/hyprland/HyprlandService.ts"
import type { HyprlandStatus } from "../services/hyprland/types.ts"
import type { CommandRunner } from "../services/process/CommandRunner.ts"
import { ClockService } from "../services/time/ClockService.ts"
import { SurfaceManager } from "./SurfaceManager.ts"
import type { ThemePresentation } from "../themes/types.ts"

// The shell surfaces and their compositor material, behind one contract.
//
// Everything a surface needs on a frame boundary lives on the far side of this
// interface: the panel geometry, the Fluid Glass session, workspace state and
// the clock. Only whole-configuration changes cross it going down, and only a
// status snapshot comes back up. That narrowness is deliberate — it is what
// lets the surfaces run in their own process without putting a process
// boundary through the target/readiness handshake, which is timing critical.
export interface SurfaceHostConfiguration {
  readonly panels: readonly DashPanelDefinition[]
  readonly fluidGlass: FluidGlassConfig
  readonly animations: AnimationsConfig
  readonly theme: ThemePresentation
}

export interface SurfaceHostStatus {
  readonly fluidGlass: FluidGlassStatus
  readonly hyprland: HyprlandStatus
  readonly bars: BarStatus | undefined
  readonly theme: Readonly<{
    state: ThemePresentation["state"]
    variant: ThemePresentation["variant"]
    paletteId: string | null
    generation: number
    generationFingerprint: string
    fluidGlassEnabled: boolean
    fallbackReason: ThemePresentation["fallbackReason"]
  }>
}

export interface SurfaceHost {
  start(configuration: SurfaceHostConfiguration): Promise<void>
  apply(configuration: SurfaceHostConfiguration): Promise<unknown>
  stop(): Promise<void>
  getStatus(): Promise<SurfaceHostStatus | null>
}

export interface InProcessSurfaceHostOptions {
  readonly application: Gtk.Application
  readonly display: Gdk.Display
  readonly diagnostics: DiagnosticService
  readonly commandRunner: CommandRunner
  readonly compositorInstance: string
  readonly eventSocketPath: string
}

// Runs the surfaces inside the caller's process. This is the whole surface
// side of the shell: the manager, its windows, the Fluid Glass session, and
// the compositor and clock feeds that drive them.
export class InProcessSurfaceHost implements SurfaceHost {
  private readonly diagnostics: DiagnosticService
  private readonly eventMonitor: HyprlandEventMonitor
  private readonly hyprland: HyprlandService
  private readonly fluidGlass: FluidGlassService
  private readonly clock: ClockService
  private readonly surfaces: SurfaceManager
  private readonly dashAnimations: DashLayerAnimations
  private lastAnimations: AnimationsConfig | null = null
  private theme: ThemePresentation | null = null
  private stopConfigSubscription: (() => void) | null = null
  private readonly eventSocketPath: string
  private readonly compositorInstance: string

  private stopTargetSubscription: (() => void) | null = null
  private stopPresentationSubscription: (() => void) | null = null
  private stopWorkspaceSubscription: (() => void) | null = null
  private stopClockSubscription: (() => void) | null = null
  private presentationRevision = 0
  private hyprlandStarted = false
  private fluidGlassStarted = false
  private surfacesStarted = false

  constructor(options: InProcessSurfaceHostOptions) {
    this.diagnostics = options.diagnostics
    this.eventSocketPath = options.eventSocketPath
    this.compositorInstance = options.compositorInstance

    const scheduler = new AgsScheduler()
    this.eventMonitor = new HyprlandEventMonitor(
      new GioEventConnector(),
      scheduler,
    )
    this.hyprland = new HyprlandService(
      new HyprlandClient(options.commandRunner),
      this.diagnostics,
      this.eventMonitor,
      scheduler,
    )
    this.clock = new ClockService(scheduler)
    this.dashAnimations = new DashLayerAnimations(
      options.commandRunner,
      options.compositorInstance,
      options.diagnostics,
    )
    this.fluidGlass = new FluidGlassService(
      new FluidGlassClient(
        new HyprctlFluidGlassTransport(
          options.commandRunner,
          options.compositorInstance,
        ),
      ),
      this.diagnostics,
      scheduler,
      AGS_MONOTONIC_CLOCK,
      this.eventMonitor,
    )
    // SurfaceManager needs a collection at construction, but the real one
    // is only known once configuration has loaded. start() replaces this
    // before any surface is created.
    this.surfaces = new SurfaceManager(
      options.application,
      options.display,
      [DEFAULT_DASH_PANEL],
      () => this.fluidGlass.status,
    )
  }

  async getStatus(): Promise<SurfaceHostStatus | null> {
    return this.status
  }

  get status(): SurfaceHostStatus {
    return {
      fluidGlass: this.fluidGlass.status,
      hyprland: this.hyprland.status,
      bars: this.surfacesStarted ? this.surfaces.status : undefined,
      theme: {
        state: this.theme?.state ?? "native",
        variant: this.theme?.variant ?? "dark",
        paletteId: this.theme?.paletteId ?? null,
        generation: this.theme?.generation ?? 0,
        generationFingerprint:
          this.theme?.generationFingerprint ?? "native:unconfigured",
        fluidGlassEnabled: this.theme?.fluidGlassEnabled ?? false,
        fallbackReason: this.theme?.fallbackReason ?? "theme-disabled",
      },
    }
  }

  async start(configuration: SurfaceHostConfiguration): Promise<void> {
    try {
      await this.startOnce(configuration)
    } catch (error) {
      // Unwind whatever was claimed. Each subsystem is torn down only if it
      // was started, so a failure part-way through does not leave a live
      // event monitor or compositor session behind.
      await this.teardown().catch(() => undefined)
      throw error
    }
  }

  private async startOnce(
    configuration: SurfaceHostConfiguration,
  ): Promise<void> {
    this.theme = configuration.theme
    this.surfaces.setAnimations(configuration.animations)
    await this.surfaces.setPanelDefinitions(
      configuration.panels,
      configuration.fluidGlass.enabled,
    )

    this.hyprlandStarted = true
    this.eventMonitor.start(this.eventSocketPath)
    this.lastAnimations = configuration.animations
    void this.dashAnimations.apply(configuration.animations)
    this.stopConfigSubscription = this.eventMonitor.subscribe((event) => {
      if (event.kind === "config" && this.lastAnimations) {
        void this.dashAnimations.apply(this.lastAnimations)
      }
    })
    await this.hyprland.start()

    this.fluidGlassStarted = true
    await this.fluidGlass.start({
      enabled: configuration.fluidGlass.enabled,
      material: configuration.fluidGlass.material,
      compositorInstance: this.compositorInstance,
    })

    this.surfacesStarted = true
    this.clock.start()
    this.stopWorkspaceSubscription = this.hyprland.subscribeStatus((status) => {
      this.surfaces.setWorkspaceStatus(status)
    })
    this.stopClockSubscription = this.clock.subscribe((status) => {
      this.surfaces.setClockStatus(status)
    })
    this.stopTargetSubscription = this.surfaces.subscribeTargets(
      ({ targets }) =>
        this.fluidGlass
          .setDesiredTargets(targets)
          .catch((error) => {
            this.diagnostics.error(
              "surface-target-reconcile-failed",
              "Fluid Glass desired targets could not be reconciled",
              {
                message:
                  error instanceof Error ? error.message : String(error),
              },
            )
          }),
    )
    this.stopPresentationSubscription = this.fluidGlass.subscribeStatus(
      (status) => {
        this.surfaces.setGlassLiveness(
          status.drawingTargets,
          status.drawingOutputs,
          status.targetLiveness,
          ++this.presentationRevision,
        )
      },
    )
    this.surfaces.start()
  }

  async apply(
    configuration: SurfaceHostConfiguration,
  ): Promise<"applied"> {
    this.theme = configuration.theme
    this.lastAnimations = configuration.animations
    void this.dashAnimations.apply(configuration.animations)
    this.surfaces.setAnimations(configuration.animations)
    await this.surfaces.setPanelDefinitions(
      configuration.panels,
      configuration.fluidGlass.enabled,
    )
    await this.fluidGlass.setMaterial(configuration.fluidGlass.material)
    await this.fluidGlass.setEnabled(configuration.fluidGlass.enabled)
    return "applied"
  }

  async stop(): Promise<void> {
    await this.teardown()
  }

  private async teardown(): Promise<void> {
    let firstError: unknown = null
    const capture = (error: unknown): void => {
      firstError ??= error
    }
    const step = async (run: () => unknown): Promise<void> => {
      try {
        await run()
      } catch (error) {
        capture(error)
      }
    }

    if (this.hyprlandStarted) {
      this.stopConfigSubscription?.()
      this.stopConfigSubscription = null
    }
    if (this.surfacesStarted) {
      this.stopTargetSubscription?.()
      this.stopTargetSubscription = null
      this.stopPresentationSubscription?.()
      this.stopPresentationSubscription = null
      this.stopWorkspaceSubscription?.()
      this.stopWorkspaceSubscription = null
      this.stopClockSubscription?.()
      this.stopClockSubscription = null
      await step(() => this.clock.stop())
    }

    if (this.fluidGlassStarted) {
      await step(() => this.fluidGlass.setDesiredTargets([]))
      await step(() => this.fluidGlass.stop())
    }

    if (this.hyprlandStarted) {
      await step(() => {
        this.hyprland.stop()
        this.eventMonitor.stop()
      })
    }

    if (this.surfacesStarted) {
      await step(() => this.surfaces.stop())
    }

    this.hyprlandStarted = false
    this.fluidGlassStarted = false
    this.surfacesStarted = false
    this.theme = null

    if (firstError !== null) {
      throw firstError
    }
  }
}
