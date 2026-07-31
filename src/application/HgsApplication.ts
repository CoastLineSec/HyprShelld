import Gdk from "gi://Gdk?version=4.0"
import Gio from "gi://Gio?version=2.0"
import GLib from "gi://GLib?version=2.0"
import GLibUnix from "gi://GLibUnix?version=2.0"
import GObject from "gi://GObject?version=2.0"
import Gtk from "gi://Gtk?version=4.0"

import { routeRequest } from "./requests"
import { ShellLifecycle } from "./ShellLifecycle.ts"
import { ConfigService } from "../config/ConfigService.ts"
import { ConfigurationReloadController } from "../config/ConfigurationReloadController.ts"
import { GioConfigFileSystem } from "../config/GioConfigFileSystem.ts"
import { resolveConfigPath } from "../config/paths.ts"
import { DiagnosticService } from "../diagnostics/DiagnosticService.ts"
import {
  AGS_MONOTONIC_CLOCK,
  AgsScheduler,
} from "../services/fluidglass/AgsScheduler.ts"
import { FluidGlassClient } from "../services/fluidglass/FluidGlassClient.ts"
import { FluidGlassService } from "../services/fluidglass/FluidGlassService.ts"
import { HyprctlFluidGlassTransport } from "../services/fluidglass/transport.ts"
import { HyprlandClient } from "../services/hyprland/HyprlandClient.ts"
import { GioEventConnector } from "../services/hyprland/GioEventConnector.ts"
import { HyprlandEventMonitor } from "../services/hyprland/HyprlandEventMonitor.ts"
import { HyprlandService } from "../services/hyprland/HyprlandService.ts"
import { AgsCommandRunner } from "../services/process/AgsCommandRunner.ts"
import { ClockService } from "../services/time/ClockService.ts"
import { SurfaceManager } from "../surfaces/SurfaceManager"
import { DEFAULT_DASH_PANEL } from "../dash/types.ts"

const APPLICATION_ID = "io.github.coastlinesec.hgs"
const SIGINT = 2
const SIGTERM = 15

export const HgsApplication = GObject.registerClass(
  class HgsApplication extends Gtk.Application {
    private readonly diagnostics = new DiagnosticService()
    private readonly commandRunner = new AgsCommandRunner()
    private readonly configService: ConfigService
    private readonly configurationReloader: ConfigurationReloadController
    private readonly eventMonitor: HyprlandEventMonitor
    private readonly hyprland: HyprlandService
    private readonly fluidGlass: FluidGlassService
    private readonly clock: ClockService
    private cssProvider: Gtk.CssProvider | null = null
    private lifecycle: ShellLifecycle | null = null
    private readonly signalSources = new Set<number>()
    private surfaces: SurfaceManager | null = null
    private stopTargetSubscription: (() => void) | null = null
    private stopPresentationSubscription: (() => void) | null = null
    private stopWorkspaceSubscription: (() => void) | null = null
    private stopClockSubscription: (() => void) | null = null
    private presentationRevision = 0
    private started = false
    private stopping: Promise<void> | null = null

    constructor(private readonly stylesheet: string) {
      super({
        applicationId: APPLICATION_ID,
        flags: Gio.ApplicationFlags.HANDLES_COMMAND_LINE,
      })

      const configPath = resolveConfigPath({
        XDG_CONFIG_HOME: GLib.getenv("XDG_CONFIG_HOME") ?? undefined,
        HOME: GLib.getenv("HOME") ?? undefined,
      })
      this.configService = new ConfigService(
        configPath,
        new GioConfigFileSystem(),
        this.diagnostics,
      )
      const compositorInstance =
        GLib.getenv("HYPRLAND_INSTANCE_SIGNATURE") ?? ""
      const scheduler = new AgsScheduler()
      this.eventMonitor = new HyprlandEventMonitor(
        new GioEventConnector(),
        scheduler,
      )
      this.hyprland = new HyprlandService(
        new HyprlandClient(this.commandRunner),
        this.diagnostics,
        this.eventMonitor,
        scheduler,
      )
      this.clock = new ClockService(scheduler)
      this.fluidGlass = new FluidGlassService(
        new FluidGlassClient(
          new HyprctlFluidGlassTransport(
            this.commandRunner,
            compositorInstance,
          ),
        ),
        this.diagnostics,
        scheduler,
        AGS_MONOTONIC_CLOCK,
        this.eventMonitor,
      )
      this.configurationReloader = new ConfigurationReloadController({
        load: () => this.configService.load(),
        apply: async ({ effective }) => {
          await this.surfaces?.setPanelDefinition(
            effective.dashPanels.panels[0],
            effective.fluidGlass.enabled,
          )
          await this.fluidGlass.setMaterial(effective.fluidGlass.material)
          await this.fluidGlass.setEnabled(effective.fluidGlass.enabled)
          this.diagnostics.setMinimumLevel(effective.diagnostics.level)
        },
        applied: ({ validity }) => {
          this.diagnostics.info(
            "configuration-reloaded",
            "Configuration was reloaded",
            { validity },
          )
        },
        rejected: ({ validity }) => {
          this.diagnostics.warning(
            "configuration-reload-rejected",
            "Configuration reload was rejected; running values are unchanged",
            { validity },
          )
        },
        failed: (error) => {
          this.diagnostics.error(
            "configuration-reload-failed",
            "Configuration reload failed",
            {
              message: error instanceof Error ? error.message : String(error),
            },
          )
        },
      })

      this.connect("shutdown", () => {
        void this.stopShell().catch(() => undefined)
      })
      this.watchSignal(SIGINT)
      this.watchSignal(SIGTERM)
    }

    vfunc_activate(): void {
      if (this.started) {
        return
      }

      this.started = true
      this.hold()
      void this.startShell().catch((error) => {
        this.diagnostics.error(
          "lifecycle-start-failed",
          "Shell startup failed",
          { message: error instanceof Error ? error.message : String(error) },
        )
        void this.requestShutdown()
      })
    }

    vfunc_command_line(commandLine: Gio.ApplicationCommandLine): number {
      this.activate()

      if (!commandLine.isRemote) {
        return 0
      }

      const args = commandLine.get_arguments()
      const result = routeRequest(args, {
        configuration: {
          path: this.configService.current?.path ?? null,
          validity: this.configService.current?.validity ?? "loading",
        },
        fluidGlass: this.fluidGlass.status,
        hyprland: {
          available: this.hyprland.status.available,
          activeWorkspace: this.hyprland.status.activeWorkspace,
          workspaces: this.hyprland.status.workspaces,
          attachments: this.hyprland.status.attachments,
        },
        bars: this.surfaces?.status,
      })

      commandLine.print_literal(`${result.response}\n`)
      commandLine.set_exit_status(result.exitCode)
      commandLine.done()

      if (result.action === "quit") {
        GLib.idle_add(GLib.PRIORITY_DEFAULT_IDLE, () => {
          void this.requestShutdown()
          return GLib.SOURCE_REMOVE
        })
      }

      if (result.action === "reload") {
        GLib.idle_add(GLib.PRIORITY_DEFAULT_IDLE, () => {
          void this.configurationReloader.request()
          return GLib.SOURCE_REMOVE
        })
      }

      return result.exitCode
    }

    private loadStyles(display: Gdk.Display): Gtk.CssProvider {
      const provider = new Gtk.CssProvider()
      provider.load_from_string(this.stylesheet)
      Gtk.StyleContext.add_provider_for_display(
        display,
        provider,
        Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION,
      )
      return provider
    }

    private watchSignal(signal: number): void {
      let sourceId = 0
      sourceId = GLibUnix.signal_add(GLib.PRIORITY_DEFAULT, signal, () => {
        this.signalSources.delete(sourceId)
        void this.requestShutdown()
        return GLib.SOURCE_REMOVE
      })
      this.signalSources.add(sourceId)
    }

    private async startShell(): Promise<void> {
      const display = Gdk.Display.get_default()
      if (!display) {
        throw new Error("No GDK display is available")
      }

      this.cssProvider = this.loadStyles(display)
      this.surfaces = new SurfaceManager(
        this,
        display,
        DEFAULT_DASH_PANEL,
        () => this.fluidGlass.status,
      )
      this.lifecycle = new ShellLifecycle({
        loadConfiguration: () => this.configService.load(),
        configurationLoaded: ({ effective }) => {
          void this.surfaces?.setPanelDefinition(
            effective.dashPanels.panels[0],
            effective.fluidGlass.enabled,
          )
          this.diagnostics.setMinimumLevel(effective.diagnostics.level)
        },
        startHyprland: async () => {
          this.eventMonitor.start(this.eventSocketPath())
          try {
            await this.hyprland.start()
          } catch (error) {
            this.eventMonitor.stop()
            throw error
          }
        },
        startFluidGlass: ({ effective }) =>
          this.fluidGlass.start({
            enabled: effective.fluidGlass.enabled,
            material: effective.fluidGlass.material,
            compositorInstance:
              GLib.getenv("HYPRLAND_INSTANCE_SIGNATURE") ?? "",
          }),
        startSurfaces: () => {
          if (!this.surfaces) return
          this.clock.start()
          this.stopWorkspaceSubscription = this.hyprland.subscribeStatus(
            (status) => this.surfaces?.setWorkspaceStatus(status),
          )
          this.stopClockSubscription = this.clock.subscribe(
            (status) => this.surfaces?.setClockStatus(status),
          )
          this.stopTargetSubscription = this.surfaces.subscribeTargets(
            ({
              targets,
              handoffTargetIds,
              morphs,
              visibilityTransitions,
            }) =>
              this.fluidGlass.setDesiredTargets(
                targets,
                {
                  handoffTargetIds,
                  morphs,
                  visibilityTransitions,
                },
              ).catch((error) => {
                this.diagnostics.error(
                  "surface-target-reconcile-failed",
                  "Fluid Glass desired targets could not be reconciled",
                  { message: error instanceof Error ? error.message : String(error) },
                )
                return Object.freeze({
                  acceptedHandoffTargetIds: Object.freeze([]),
                  acceptedMorphs: Object.freeze([]),
                  acceptedVisibilityTransitions: Object.freeze([]),
                })
              }),
          )
          this.stopPresentationSubscription = this.fluidGlass.subscribeStatus(
            () => {
              if (!this.surfaces) return
              const revision = ++this.presentationRevision
              for (const target of this.surfaces.glassTargets) {
                this.surfaces.setTargetGlassReady(
                  target.id,
                  this.fluidGlass.isTargetPresented(target.id),
                  revision,
                )
              }
            },
          )
          this.surfaces.start()
        },
        stopSurfaceTargetChanges: () => {
          this.stopTargetSubscription?.()
          this.stopTargetSubscription = null
          this.stopPresentationSubscription?.()
          this.stopPresentationSubscription = null
          this.stopWorkspaceSubscription?.()
          this.stopWorkspaceSubscription = null
          this.stopClockSubscription?.()
          this.stopClockSubscription = null
          this.clock.stop()
        },
        clearDesiredTargets: () =>
          this.fluidGlass.setDesiredTargets([]).then(() => {}),
        stopFluidGlass: () => this.fluidGlass.stop(),
        stopHyprland: () => {
          this.hyprland.stop()
          this.eventMonitor.stop()
        },
        stopSurfaces: () => this.surfaces?.stop(),
      })
      await this.lifecycle.start()
    }

    private eventSocketPath(): string {
      return GLib.build_filenamev([
        GLib.getenv("XDG_RUNTIME_DIR") ?? "",
        "hypr",
        GLib.getenv("HYPRLAND_INSTANCE_SIGNATURE") ?? "",
        ".socket2.sock",
      ])
    }

    private stopShell(): Promise<void> {
      if (this.stopping) {
        return this.stopping
      }
      this.stopping = this.stopShellOnce()
      return this.stopping
    }

    private async stopShellOnce(): Promise<void> {
      for (const sourceId of this.signalSources) {
        GLib.Source.remove(sourceId)
      }
      this.signalSources.clear()

      if (!this.started) {
        return
      }

      let stopError: unknown = null
      try {
        await this.lifecycle?.stop()
      } catch (error) {
        stopError = error
        this.diagnostics.error(
          "lifecycle-stop-failed",
          "One or more shell cleanup operations failed",
          { message: error instanceof Error ? error.message : String(error) },
        )
      }
      this.lifecycle = null
      this.surfaces = null

      const display = Gdk.Display.get_default()
      if (display && this.cssProvider) {
        Gtk.StyleContext.remove_provider_for_display(display, this.cssProvider)
      }

      this.cssProvider = null
      this.started = false
      this.release()
      if (stopError !== null) throw stopError
    }

    private async requestShutdown(): Promise<void> {
      try {
        await this.stopShell()
      } catch {
        // stopShellOnce has already recorded the cleanup failure.
      } finally {
        this.quit()
      }
    }
  },
)
