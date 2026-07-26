import Gdk from "gi://Gdk?version=4.0"
import Gio from "gi://Gio?version=2.0"
import GLib from "gi://GLib?version=2.0"
import GLibUnix from "gi://GLibUnix?version=2.0"
import GObject from "gi://GObject?version=2.0"
import Gtk from "gi://Gtk?version=4.0"

import { routeRequest } from "./requests"
import { SurfaceManager } from "../surfaces/SurfaceManager"

const APPLICATION_ID = "io.github.coastlinesec.hgs"
const SIGINT = 2
const SIGTERM = 15

export const HgsApplication = GObject.registerClass(
  class HgsApplication extends Gtk.Application {
    private cssProvider: Gtk.CssProvider | null = null
    private readonly signalSources = new Set<number>()
    private surfaces: SurfaceManager | null = null
    private started = false

    constructor(private readonly stylesheet: string) {
      super({
        applicationId: APPLICATION_ID,
        flags: Gio.ApplicationFlags.HANDLES_COMMAND_LINE,
      })

      this.connect("shutdown", () => this.stopShell())
      this.watchSignal(SIGINT)
      this.watchSignal(SIGTERM)
    }

    vfunc_activate(): void {
      if (this.started) {
        return
      }

      const display = Gdk.Display.get_default()
      if (!display) {
        throw new Error("No GDK display is available")
      }

      this.started = true
      this.hold()
      this.cssProvider = this.loadStyles(display)
      this.surfaces = new SurfaceManager(this, display)
      this.surfaces.start()
    }

    vfunc_command_line(commandLine: Gio.ApplicationCommandLine): number {
      this.activate()

      if (!commandLine.isRemote) {
        return 0
      }

      const args = commandLine.get_arguments()
      const result = routeRequest(args, {
        surfaceCount: this.surfaces?.size ?? 0,
      })

      commandLine.print_literal(`${result.response}\n`)
      commandLine.set_exit_status(result.exitCode)
      commandLine.done()

      if (result.action === "quit") {
        GLib.idle_add(GLib.PRIORITY_DEFAULT_IDLE, () => {
          this.quit()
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
        this.quit()
        return GLib.SOURCE_REMOVE
      })
      this.signalSources.add(sourceId)
    }

    private stopShell(): void {
      for (const sourceId of this.signalSources) {
        GLib.Source.remove(sourceId)
      }
      this.signalSources.clear()

      if (!this.started) {
        return
      }

      this.surfaces?.stop()
      this.surfaces = null

      const display = Gdk.Display.get_default()
      if (display && this.cssProvider) {
        Gtk.StyleContext.remove_provider_for_display(display, this.cssProvider)
      }

      this.cssProvider = null
      this.started = false
      this.release()
    }
  },
)
