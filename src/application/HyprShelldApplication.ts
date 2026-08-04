import Gio from "gi://Gio?version=2.0"
import GLib from "gi://GLib?version=2.0"
import GLibUnix from "gi://GLibUnix?version=2.0"
import GObject from "gi://GObject?version=2.0"

import { statusResponse, type RequestContext } from "./requests.ts"
import { ShellLifecycle } from "./ShellLifecycle.ts"
import { DaemonControlService } from "./DaemonControlService.ts"
import { CONTROL_ACCEPTED } from "./controlProtocol.ts"
import { ConfigService } from "../config/ConfigService.ts"
import { ConfigurationReloadController } from "../config/ConfigurationReloadController.ts"
import { GioConfigFileSystem } from "../config/GioConfigFileSystem.ts"
import { selectConfigPath } from "../config/paths.ts"
import type { HyprShelldConfig } from "../config/types.ts"
import {
  SupervisedColorsHost,
  resolveColorsExecutable,
} from "../colors/SupervisedColorsHost.ts"
import {
  FileColorsStateStore,
  resolveColorsStatePath,
} from "../colors/ColorsStateStore.ts"
import { DiagnosticService } from "../diagnostics/DiagnosticService.ts"
import { ComponentRegistry } from "../supervision/ComponentRegistry.ts"
import {
  SupervisedSurfaceHost,
  resolveSurfacesExecutable,
} from "../surfaces/SupervisedSurfaceHost.ts"
import type { SurfaceHostConfiguration } from "../surfaces/SurfaceHost.ts"
import type { StatusResponse } from "./status.ts"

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
    private readonly control: DaemonControlService
    private lifecycle: ShellLifecycle | null = null
    private readonly signalSources = new Set<number>()
    private surfaceHost: SupervisedSurfaceHost | null = null
    private colorsHost: SupervisedColorsHost | null = null
    private started = false
    private stopping: Promise<void> | null = null

    constructor() {
      super({
        applicationId: APPLICATION_ID,
        flags: Gio.ApplicationFlags.DEFAULT_FLAGS,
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
          await this.colorsHost?.apply(effective.colors)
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
      this.control = new DaemonControlService({
        getStatus: () => this.currentStatus(),
        reload: () => {
          GLib.idle_add(GLib.PRIORITY_DEFAULT_IDLE, () => {
            void this.configurationReloader.request()
            return GLib.SOURCE_REMOVE
          })
        },
        restartComponent: async (componentId) => {
          if (!this.components.has(componentId)) {
            return {
              accepted: false,
              code: "unknown-component",
              message: `Unknown component: ${componentId}`,
            }
          }
          await this.components.restart(componentId)
          return CONTROL_ACCEPTED
        },
        quit: () => {
          GLib.idle_add(GLib.PRIORITY_DEFAULT_IDLE, () => {
            void this.requestShutdown()
            return GLib.SOURCE_REMOVE
          })
        },
        failed: (operation, error) => {
          this.diagnostics.error(
            "daemon-control-failed",
            "A daemon control request failed",
            {
              operation,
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

    vfunc_dbus_register(
      connection: Gio.DBusConnection,
      objectPath: string,
    ): boolean {
      if (!super.vfunc_dbus_register(connection, objectPath)) return false
      try {
        this.control.export(connection)
        return true
      } catch (error) {
        this.diagnostics.error(
          "daemon-control-export-failed",
          "The daemon control interface could not be exported",
          { message: error instanceof Error ? error.message : String(error) },
        )
        super.vfunc_dbus_unregister(connection, objectPath)
        return false
      }
    }

    vfunc_dbus_unregister(
      connection: Gio.DBusConnection,
      objectPath: string,
    ): void {
      this.control.unexport()
      super.vfunc_dbus_unregister(connection, objectPath)
    }

    private async currentStatus(): Promise<StatusResponse> {
      const [surfaces, colors] = await Promise.all([
        this.surfaceHost?.getStatus() ?? Promise.resolve(null),
        this.colorsHost?.getStatus() ?? Promise.resolve(null),
      ])
      const context: RequestContext = {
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
        colors: colors ?? undefined,
        bars: surfaces?.bars,
      }
      return statusResponse(context)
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
      const colors = new SupervisedColorsHost({
        executable: resolveColorsExecutable(),
        diagnostics: this.diagnostics,
        stateStore: new FileColorsStateStore(
          resolveColorsStatePath({
            XDG_STATE_HOME: GLib.getenv("XDG_STATE_HOME") ?? undefined,
            HOME: GLib.getenv("HOME") ?? undefined,
          }),
          new GioConfigFileSystem(),
        ),
      })
      this.surfaceHost = host
      this.colorsHost = colors
      this.lifecycle = new ShellLifecycle({
        loadConfiguration: () => this.configService.load(),
        configurationLoaded: ({ effective }) => {
          this.diagnostics.setMinimumLevel(effective.diagnostics.level)
        },
        startColors: ({ effective }) => colors.start(effective.colors),
        stopColors: () => colors.stop(),
        startSurfaces: ({ effective }) =>
          host.start(surfaceConfiguration(effective)),
        stopSurfaces: () => host.stop(),
      })
      await this.lifecycle.start()
      this.components.register(host)
      this.components.register(colors)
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
      if (this.colorsHost) this.components.unregister(this.colorsHost.id)
      this.surfaceHost = null
      this.colorsHost = null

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
