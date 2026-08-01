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
import type { HgsConfig } from "../config/types.ts"
import { DiagnosticService } from "../diagnostics/DiagnosticService.ts"
import { AgsCommandRunner } from "../services/process/AgsCommandRunner.ts"
import {
  InProcessSurfaceHost,
  type SurfaceHost,
  type SurfaceHostConfiguration,
} from "../surfaces/SurfaceHost.ts"

const APPLICATION_ID = "io.github.coastlinesec.hgs"
const SIGINT = 2
const SIGTERM = 15

function surfaceConfiguration(
  effective: HgsConfig,
): SurfaceHostConfiguration {
  return {
    panel: effective.dashPanels.panels[0],
    fluidGlass: effective.fluidGlass,
  }
}

export const HgsApplication = GObject.registerClass(
  class HgsApplication extends Gtk.Application {
    private readonly diagnostics = new DiagnosticService()
    private readonly commandRunner = new AgsCommandRunner()
    private readonly configService: ConfigService
    private readonly configurationReloader: ConfigurationReloadController
    private cssProvider: Gtk.CssProvider | null = null
    private lifecycle: ShellLifecycle | null = null
    private readonly signalSources = new Set<number>()
    private surfaceHost: SurfaceHost | null = null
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
      this.configurationReloader = new ConfigurationReloadController({
        load: () => this.configService.load(),
        apply: async ({ effective }) => {
          await this.surfaceHost?.apply(surfaceConfiguration(effective))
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
      const surfaces = this.surfaceHost?.status
      const result = routeRequest(args, {
        configuration: {
          path: this.configService.current?.path ?? null,
          validity: this.configService.current?.validity ?? "loading",
        },
        fluidGlass: surfaces?.fluidGlass,
        hyprland: surfaces && {
          available: surfaces.hyprland.available,
          activeWorkspace: surfaces.hyprland.activeWorkspace,
          workspaces: surfaces.hyprland.workspaces,
          attachments: surfaces.hyprland.attachments,
        },
        bars: surfaces?.bars,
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
      const host = new InProcessSurfaceHost({
        application: this,
        display,
        diagnostics: this.diagnostics,
        commandRunner: this.commandRunner,
        compositorInstance:
          GLib.getenv("HYPRLAND_INSTANCE_SIGNATURE") ?? "",
        eventSocketPath: this.eventSocketPath(),
      })
      this.surfaceHost = host
      this.lifecycle = new ShellLifecycle({
        loadConfiguration: () => this.configService.load(),
        configurationLoaded: ({ effective }) => {
          this.diagnostics.setMinimumLevel(effective.diagnostics.level)
        },
        startSurfaces: ({ effective }) =>
          host.start(surfaceConfiguration(effective)),
        stopSurfaces: () => host.stop(),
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
      this.surfaceHost = null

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
