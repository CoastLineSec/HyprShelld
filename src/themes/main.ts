import Gio from "gi://Gio?version=2.0"
import GioUnix from "gi://GioUnix?version=2.0"
import GLib from "gi://GLib?version=2.0"
import GLibUnix from "gi://GLibUnix?version=2.0"
import GObject from "gi://GObject?version=2.0"
import { exit, programArgs } from "system"

import { DiagnosticService } from "../diagnostics/DiagnosticService.ts"
import { AgsCommandRunner } from "../services/process/AgsCommandRunner.ts"
import { LineAssembler } from "../surfaces/protocol.ts"
import { ThemeRuntime } from "./ThemeRuntime.ts"
import {
  GhosttyThemeAdapter,
  reloadGhostty,
  resolveGhosttyThemePaths,
} from "./adapters/GhosttyThemeAdapter.ts"
import { GioThemeTargetFileSystem } from "./adapters/GioThemeTargetFileSystem.ts"
import { ThemeTargetManager } from "./adapters/ThemeTargetManager.ts"
import {
  THEME_COMPONENT_ID,
  THEME_PROTOCOL_VERSION,
  encodeThemeMessage,
  parseThemeSupervisorMessage,
  type ThemeWorkerMessage,
} from "./protocol.ts"

const APPLICATION_ID = "io.github.coastlinesec.hyprshelld.Themed"
const CHANNEL_CHUNK_BYTES = 65_536
const SIGINT = 2
const SIGTERM = 15

const ThemeApplication = GObject.registerClass(
  class ThemeApplication extends Gio.Application {
    private readonly diagnostics = new DiagnosticService()
    private readonly commandRunner = new AgsCommandRunner()
    private readonly runtime = new ThemeRuntime(new ThemeTargetManager([
      new GhosttyThemeAdapter({
        fileSystem: new GioThemeTargetFileSystem(),
        paths: resolveGhosttyThemePaths({
          XDG_CONFIG_HOME: GLib.getenv("XDG_CONFIG_HOME") ?? undefined,
          HOME: GLib.getenv("HOME") ?? undefined,
        }),
        detected: () => GLib.find_program_in_path("ghostty") !== null,
        reload: () => reloadGhostty(this.commandRunner),
      }),
    ]))
    private readonly assembler = new LineAssembler()
    private readonly signalSources = new Set<number>()
    private stdin: Gio.InputStream | null = null
    private stdout: Gio.OutputStream | null = null
    private writeQueue: Promise<void> = Promise.resolve()
    private configureQueue: Promise<void> = Promise.resolve()
    private started = false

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
        protocolVersion: THEME_PROTOCOL_VERSION,
        componentId: THEME_COMPONENT_ID,
      })
    }

    private readChunk(): void {
      this.stdin?.read_bytes_async(
        CHANNEL_CHUNK_BYTES,
        GLib.PRIORITY_DEFAULT,
        null,
        (source, result) => {
          let data: Uint8Array | null = null
          try {
            data = (source as Gio.InputStream).read_bytes_finish(result).get_data()
          } catch (error) {
            this.diagnostics.error("theme-channel-failed", "The supervisor channel could not be read", {
              message: error instanceof Error ? error.message : String(error),
            })
            this.quit()
            return
          }
          if (!data || data.length === 0) {
            this.quit()
            return
          }
          for (const line of this.assembler.pushBytes(data)) this.handle(line)
          this.readChunk()
        },
      )
    }

    private handle(line: string): void {
      const message = parseThemeSupervisorMessage(line)
      if (!message) {
        this.diagnostics.warning("theme-message-invalid", "A theme service message was ignored")
        return
      }
      if (message.type === "stop") {
        this.quit()
        return
      }
      if (message.type === "status") {
        this.send({
          type: "result",
          protocolVersion: THEME_PROTOCOL_VERSION,
          id: message.id,
          ...(this.runtime.status ? { status: this.runtime.status } : {}),
        })
        return
      }
      this.configureQueue = this.configureQueue.then(async () => {
        try {
          const result = await this.runtime.configure(message.configuration)
          this.send({
            type: "result",
            protocolVersion: THEME_PROTOCOL_VERSION,
            id: message.id,
            appliedConfigurationGeneration: message.configurationGeneration,
            status: result.status,
          })
          if (result.published) {
            this.send({
              type: "theme-published",
              protocolVersion: THEME_PROTOCOL_VERSION,
              status: result.status,
            })
          }
        } catch (error) {
          this.send({
            type: "result",
            protocolVersion: THEME_PROTOCOL_VERSION,
            id: message.id,
            error: error instanceof Error ? error.message : String(error),
          })
        }
      })
    }

    private send(message: ThemeWorkerMessage): void {
      const stream = this.stdout
      if (!stream) return
      const payload = new TextEncoder().encode(encodeThemeMessage(message))
      this.writeQueue = this.writeQueue.then(() => new Promise<void>((resolve) => {
        stream.write_all_async(payload, GLib.PRIORITY_DEFAULT, null, (source, result) => {
          try {
            ;(source as Gio.OutputStream).write_all_finish(result)
          } catch {
            // The read side exits when the supervisor closes the channel.
          }
          resolve()
        })
      }))
    }

    private watchSignal(signal: number): void {
      this.signalSources.add(GLibUnix.signal_add(GLib.PRIORITY_DEFAULT, signal, () => {
        this.quit()
        return GLib.SOURCE_REMOVE
      }))
    }

    private teardown(): void {
      for (const sourceId of this.signalSources) GLib.Source.remove(sourceId)
      this.signalSources.clear()
      this.stdin?.close(null)
      this.stdin = null
      this.stdout = null
      if (this.started) this.release()
      this.started = false
    }
  },
)

const application = new ThemeApplication()
exit(await application.runAsync(programArgs))
