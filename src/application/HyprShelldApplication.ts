import Gio from "gi://Gio?version=2.0"
import GLib from "gi://GLib?version=2.0"
import GLibUnix from "gi://GLibUnix?version=2.0"
import GObject from "gi://GObject?version=2.0"

import { requestNeedsSurfaceStatus, routeRequest } from "./requests.ts"
import { launchSettings } from "../settings/launch.ts"
import { ShellLifecycle } from "./ShellLifecycle.ts"
import { ConfigService } from "../config/ConfigService.ts"
import { ConfigurationReloadController } from "../config/ConfigurationReloadController.ts"
import { GioConfigFileSystem } from "../config/GioConfigFileSystem.ts"
import { selectConfigPath } from "../config/paths.ts"
import type { HyprShelldConfig } from "../config/types.ts"
import { DiagnosticService } from "../diagnostics/DiagnosticService.ts"
import { ComponentRegistry } from "../supervision/ComponentRegistry.ts"
import {
  SupervisedSurfaceHost,
  resolveSurfacesExecutable,
} from "../surfaces/SupervisedSurfaceHost.ts"
import type { SurfaceHostConfiguration } from "../surfaces/SurfaceHost.ts"

const APPLICATION_ID = "io.github.coastlinesec.hyprshelld"
const SIGINT = 2
const SIGTERM = 15

function surfaceConfiguration(
  effective: HyprShelldConfig,
): SurfaceHostConfiguration {
  return {
    panels: effective.dashPanels.panels,
    fluidGlass: effective.fluidGlass,
    animations: effective.animations,
  }
}

export const HyprShelldApplication = GObject.registerClass(
  class HyprShelldApplication extends Gio.Application {
    private readonly diagnostics = new DiagnosticService()
    private readonly configService: ConfigService
    private readonly configurationReloader: ConfigurationReloadController
    private readonly components = new ComponentRegistry()
    private lifecycle: ShellLifecycle | null = null
    private readonly signalSources = new Set<number>()
    private surfaceHost: SupervisedSurfaceHost | null = null
    private started = false
    private stopping: Promise<void> | null = null

    constructor() {
      super({
        applicationId: APPLICATION_ID,
        flags: Gio.ApplicationFlags.HANDLES_COMMAND_LINE,
      })

      const configPath = selectConfigPath(
        {
          XDG_CONFIG_HOME: GLib.getenv("XDG_CONFIG_HOME") ?? undefined,
          HOME: GLib.getenv("HOME") ?? undefined,
        },
        (path) => GLib.file_test(path, GLib.FileTest.EXISTS),
      )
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
      if (!commandLine.isRemote) {
        // This invocation IS the primary instance. A bare `hyprshelld` is the shell
        // starting; `hyprshelld <command>` with no shell running is a query that
        // must answer and exit — activating here is what once let a status
        // probe (or the Settings app losing a race) boot a whole shell.
        const args = commandLine.get_arguments()
        if (args.length > 0) {
          // Settings must open on a machine where the shell will not boot —
          // a broken configuration is exactly what it exists to repair — so
          // it launches directly rather than answering not-running.
          if (args[0] === "settings") {
            const launched = launchSettings()
            commandLine.print_literal(
              `${JSON.stringify(
                launched.ok
                  ? { ok: true, result: { opening: "settings" } }
                  : {
                      ok: false,
                      error: {
                        code: "settings-launch-failed",
                        message: launched.error ?? "unknown",
                      },
                    },
              )}\n`,
            )
            commandLine.set_exit_status(launched.ok ? 0 : 1)
            commandLine.done()
            return launched.ok ? 0 : 1
          }
          commandLine.print_literal(
            `${JSON.stringify({
              ok: false,
              error: {
                code: "shell-not-running",
                message: "No HyprShelld instance is running",
              },
            })}\n`,
          )
          commandLine.set_exit_status(3)
          commandLine.done()
          return 3
        }
        this.activate()
        return 0
      }

      // Status needs a bounded round trip to the Dash component. Other
      // commands remain entirely within the daemon. The invocation is held
      // until whichever path it needs is complete.
      this.hold()
      void this.answer(commandLine).finally(() => this.release())
      return 0
    }

    private async answer(
      commandLine: Gio.ApplicationCommandLine,
    ): Promise<void> {
      const args = commandLine.get_arguments()
      const surfaces = requestNeedsSurfaceStatus(args)
        ? (await this.surfaceHost?.getStatus()) ?? null
        : null
      const result = routeRequest(args, {
        configuration: {
          path: this.configService.current?.path ?? null,
          validity: this.configService.current?.validity ?? "loading",
        },
        fluidGlass: surfaces?.fluidGlass,
        hyprland: surfaces
          ? {
              available: surfaces.hyprland.available,
              activeWorkspace: surfaces.hyprland.activeWorkspace,
              workspaces: surfaces.hyprland.workspaces,
              attachments: surfaces.hyprland.attachments,
            }
          : undefined,
        components: this.components.health,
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

      // `hyprshelld settings` is normally intercepted before the application exists,
      // but a caller invoking the running shell directly over D-Bus reaches
      // this path — the action must open Settings here too, not vanish.
      if (result.action === "launch-settings") {
        const launched = launchSettings()
        if (!launched.ok) {
          this.diagnostics.error(
            "settings-launch-failed",
            "HyprShelld Settings could not be started",
            { message: launched.error ?? "unknown" },
          )
        }
      }

      const restartComponentId = result.componentId
      if (result.action === "restart-component" && restartComponentId) {
        GLib.idle_add(GLib.PRIORITY_DEFAULT_IDLE, () => {
          void this.components.restart(restartComponentId)
          return GLib.SOURCE_REMOVE
        })
      }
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
      const host = new SupervisedSurfaceHost({
        executable: resolveSurfacesExecutable(),
        diagnostics: this.diagnostics,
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
      this.components.register(host)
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
      if (this.surfaceHost) this.components.unregister(this.surfaceHost.id)
      this.surfaceHost = null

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
