import Gdk from "gi://Gdk?version=4.0"
import Gio from "gi://Gio?version=2.0"
import GioUnix from "gi://GioUnix?version=2.0"
import GLib from "gi://GLib?version=2.0"
import GLibUnix from "gi://GLibUnix?version=2.0"
import GObject from "gi://GObject?version=2.0"
import Gtk from "gi://Gtk?version=4.0"
import { exit, programArgs } from "system"

import { DiagnosticService } from "../diagnostics/DiagnosticService.ts"
import { AgsCommandRunner } from "../services/process/AgsCommandRunner.ts"
import {
  InProcessSurfaceHost,
  type SurfaceHostConfiguration,
} from "./SurfaceHost.ts"
import {
  COMPONENT_PROTOCOL_VERSION,
  LineAssembler,
  SURFACE_COMPONENT_ID,
  encodeMessage,
  parseSupervisorMessage,
} from "./protocol.ts"
import stylesheet from "../styles/bar.css"

// The surfaces process: bar, dock and frame, and the one Fluid Glass session
// that serves them. The supervisor spawns it, sends configuration on stdin and
// reads status from stdout. It owns no configuration file, no IPC name and no
// keybinds, so a fault here cannot take those down with it.
//
// Nothing in this process may write to stdout except send() below. GJS
// sends console.log and console.error to stderr, which the supervisor
// inherits, so diagnostics reach the journal without corrupting the channel.

const APPLICATION_ID = "io.github.coastlinesec.hyprshelld.Surfaces"
const CHANNEL_CHUNK_BYTES = 65_536
const SIGINT = 2
const SIGTERM = 15

const SurfacesApplication = GObject.registerClass(
  class SurfacesApplication extends Gtk.Application {
    private readonly diagnostics = new DiagnosticService()
    private readonly commandRunner = new AgsCommandRunner()
    private readonly assembler = new LineAssembler()
    private host: InProcessSurfaceHost | null = null
    private cssProvider: Gtk.CssProvider | null = null
    private themeCssProvider: Gtk.CssProvider | null = null
    private themeFingerprint: string | null = null

    private started = false
    private readonly signalSources = new Set<number>()
    private stdin: Gio.InputStream | null = null
    private stdout: Gio.OutputStream | null = null
    private writeQueue: Promise<void> = Promise.resolve()

    constructor() {
      super({
        applicationId: APPLICATION_ID,
        flags: Gio.ApplicationFlags.NON_UNIQUE,
      })
      this.connect("shutdown", () => this.teardown())
      this.watchSignal(SIGINT)
      this.watchSignal(SIGTERM)
    }

    vfunc_activate(): void {
      if (this.started) return
      this.started = true
      this.hold()

      this.stdout = new GioUnix.OutputStream({ fd: 1, closeFd: false })
      this.stdin = new GioUnix.InputStream({ fd: 0, closeFd: false })
      this.readChunk()
      this.send({
        type: "hello",
        protocolVersion: COMPONENT_PROTOCOL_VERSION,
        componentId: SURFACE_COMPONENT_ID,
      })
    }

    // Chunked, not line-oriented: see the matching note in the supervisor.
    private readChunk(): void {
      this.stdin?.read_bytes_async(
        CHANNEL_CHUNK_BYTES,
        GLib.PRIORITY_DEFAULT,
        null,
        (source, result) => {
          let bytes: GLib.Bytes | null = null
          try {
            bytes = (source as Gio.InputStream).read_bytes_finish(result)
          } catch (error) {
            this.diagnostics.error(
              "supervisor-channel-failed",
              "The supervisor channel could not be read",
              {
                message:
                  error instanceof Error ? error.message : String(error),
              },
            )
            this.quit()
            return
          }
          const data = bytes?.get_data()
          if (!data || data.length === 0) {
            // End of stream: the supervisor is gone, so the surfaces go too.
            this.quit()
            return
          }
          for (const line of this.assembler.pushBytes(data)) {
            this.handle(line)
          }
          this.readChunk()
        },
      )
    }

    private handle(line: string): void {
      const message = parseSupervisorMessage(line)
      if (!message) {
        this.diagnostics.warning(
          "supervisor-message-invalid",
          "A supervisor message could not be understood and was ignored",
        )
        return
      }
      if (message.type === "stop") {
        this.quit()
        return
      }
      if (message.type === "status") {
        // Answered from live state, so a reader always sees the current
        // surfaces rather than whatever was last broadcast.
        this.send({
          type: "result",
          protocolVersion: COMPONENT_PROTOCOL_VERSION,
          id: message.id,
          ...(this.host ? { status: this.host.status } : {}),
        })
        return
      }
      void this.configure(
        message.id,
        message.configurationGeneration,
        message.configuration,
      )
    }

    private async configure(
      id: number,
      configurationGeneration: number,
      configuration: SurfaceHostConfiguration,
    ): Promise<void> {
      try {
        if (!this.host) {
          const display = Gdk.Display.get_default()
          if (!display) throw new Error("No GDK display is available")
          this.cssProvider = this.loadStyles(display)
          this.applyThemeStyles(display, configuration)
          const host = new InProcessSurfaceHost({
            application: this,
            display,
            diagnostics: this.diagnostics,
            commandRunner: this.commandRunner,
            compositorInstance:
              GLib.getenv("HYPRLAND_INSTANCE_SIGNATURE") ?? "",
            eventSocketPath: eventSocketPath(),
          })
          this.host = host
          await host.start(configuration)
        } else {
          const display = Gdk.Display.get_default()
          if (!display) throw new Error("No GDK display is available")
          this.applyThemeStyles(display, configuration)
          await this.host.apply(configuration)
        }
        this.send({
          type: "result",
          protocolVersion: COMPONENT_PROTOCOL_VERSION,
          id,
          appliedConfigurationGeneration: configurationGeneration,
        })
      } catch (error) {
        this.diagnostics.error(
          "surfaces-configure-failed",
          "The surfaces could not be configured",
          { message: error instanceof Error ? error.message : String(error) },
        )
        this.send({
          type: "result",
          protocolVersion: COMPONENT_PROTOCOL_VERSION,
          id,
          error: error instanceof Error ? error.message : String(error),
        })
        // Exiting lets the supervisor apply its restart policy rather than
        // leaving a process alive with no surfaces on screen.
        this.quit()
      }
    }

    // Serialised asynchronous writes. Replies are small and infrequent now,
    // but a synchronous write would still block the whole main loop if the
    // supervisor ever stopped reading.
    private send(message: Parameters<typeof encodeMessage>[0]): void {
      const stream = this.stdout
      if (!stream) return
      const payload = new TextEncoder().encode(encodeMessage(message))
      this.writeQueue = this.writeQueue.then(
        () =>
          new Promise<void>((resolve) => {
            stream.write_all_async(
              payload,
              GLib.PRIORITY_DEFAULT,
              null,
              (source, result) => {
                try {
                  ;(source as Gio.OutputStream).write_all_finish(result)
                } catch {
                  // The supervisor is gone; the read side observes end of
                  // stream and quits.
                }
                resolve()
              },
            )
          }),
      )
    }

    private loadStyles(display: Gdk.Display): Gtk.CssProvider {
      const provider = new Gtk.CssProvider()
      provider.load_from_string(stylesheet)
      Gtk.StyleContext.add_provider_for_display(
        display,
        provider,
        Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION,
      )
      return provider
    }

    private applyThemeStyles(
      display: Gdk.Display,
      configuration: SurfaceHostConfiguration,
    ): void {
      if (this.themeFingerprint === configuration.theme.generationFingerprint) {
        return
      }
      if (this.themeCssProvider) {
        Gtk.StyleContext.remove_provider_for_display(display, this.themeCssProvider)
        this.themeCssProvider = null
      }
      this.themeFingerprint = configuration.theme.generationFingerprint
      if (configuration.theme.stylesheet.length === 0) return

      const provider = new Gtk.CssProvider()
      provider.load_from_string(configuration.theme.stylesheet)
      Gtk.StyleContext.add_provider_for_display(
        display,
        provider,
        Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION + 1,
      )
      this.themeCssProvider = provider
    }

    private watchSignal(signal: number): void {
      this.signalSources.add(
        GLibUnix.signal_add(GLib.PRIORITY_DEFAULT, signal, () => {
          this.quit()
          return GLib.SOURCE_REMOVE
        }),
      )
    }

    private teardown(): void {
      for (const source of this.signalSources) GLib.source_remove(source)
      this.signalSources.clear()
      const host = this.host
      this.host = null
      if (host) {
        void host.stop().catch(() => undefined)
      }
      const display = Gdk.Display.get_default()
      if (display && this.cssProvider) {
        Gtk.StyleContext.remove_provider_for_display(display, this.cssProvider)
      }
      if (display && this.themeCssProvider) {
        Gtk.StyleContext.remove_provider_for_display(display, this.themeCssProvider)
      }
      this.cssProvider = null
      this.themeCssProvider = null
      this.themeFingerprint = null
      if (this.started) {
        this.started = false
        this.release()
      }
    }
  },
)

function eventSocketPath(): string {
  return GLib.build_filenamev([
    GLib.getenv("XDG_RUNTIME_DIR") ?? "",
    "hypr",
    GLib.getenv("HYPRLAND_INSTANCE_SIGNATURE") ?? "",
    ".socket2.sock",
  ])
}

const application = new SurfacesApplication()
exit(await application.runAsync(programArgs))
