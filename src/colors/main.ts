import Gio from "gi://Gio?version=2.0"
import GioUnix from "gi://GioUnix?version=2.0"
import GLib from "gi://GLib?version=2.0"
import GLibUnix from "gi://GLibUnix?version=2.0"
import GObject from "gi://GObject?version=2.0"
import { exit, programArgs } from "system"

import { DiagnosticService } from "../diagnostics/DiagnosticService.ts"
import { ColorsRuntime } from "./ColorsRuntime.ts"
import {
  COLORS_COMPONENT_ID,
  COLORS_PROTOCOL_VERSION,
  encodeColorsMessage,
  parseColorsSupervisorMessage,
  type ColorsWorkerMessage,
} from "./protocol.ts"
import { LineAssembler } from "../surfaces/protocol.ts"

const APPLICATION_ID = "io.github.coastlinesec.hyprshelld.Colord"
const CHANNEL_CHUNK_BYTES = 65_536
const SIGINT = 2
const SIGTERM = 15

const ColorsApplication = GObject.registerClass(
  class ColorsApplication extends Gio.Application {
    private readonly diagnostics = new DiagnosticService()
    private readonly runtime = new ColorsRuntime()
    private readonly assembler = new LineAssembler()
    private readonly signalSources = new Set<number>()
    private stdin: Gio.InputStream | null = null
    private stdout: Gio.OutputStream | null = null
    private writeQueue: Promise<void> = Promise.resolve()
    private started = false

    constructor() {
      super({ applicationId: APPLICATION_ID, flags: Gio.ApplicationFlags.NON_UNIQUE })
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
        protocolVersion: COLORS_PROTOCOL_VERSION,
        componentId: COLORS_COMPONENT_ID,
      })
    }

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
            this.diagnostics.error("supervisor-channel-failed", "The HyprShellColord supervisor channel could not be read", {
              message: error instanceof Error ? error.message : String(error),
            })
            this.quit()
            return
          }
          const data = bytes?.get_data()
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
      const message = parseColorsSupervisorMessage(line)
      if (!message) {
        this.diagnostics.warning("supervisor-message-invalid", "A HyprShellColord supervisor message was ignored")
        return
      }
      if (message.type === "stop") {
        this.quit()
        return
      }
      if (message.type === "status") {
        this.send({
          type: "result",
          protocolVersion: COLORS_PROTOCOL_VERSION,
          id: message.id,
          status: this.runtime.status,
        })
        return
      }
      try {
        const result = this.runtime.configure(message.configuration)
        if (result.published) {
          this.send({
            type: "palette-published",
            protocolVersion: COLORS_PROTOCOL_VERSION,
            status: result.status,
          })
        }
        this.send({
          type: "result",
          protocolVersion: COLORS_PROTOCOL_VERSION,
          id: message.id,
          appliedConfigurationGeneration: message.configurationGeneration,
          status: result.status,
        })
      } catch (error) {
        this.send({
          type: "result",
          protocolVersion: COLORS_PROTOCOL_VERSION,
          id: message.id,
          error: error instanceof Error ? error.message : String(error),
        })
        this.quit()
      }
    }

    private send(message: ColorsWorkerMessage): void {
      const stream = this.stdout
      if (!stream) return
      const payload = new TextEncoder().encode(encodeColorsMessage(message))
      this.writeQueue = this.writeQueue.then(() =>
        new Promise<void>((resolve) => {
          stream.write_all_async(payload, GLib.PRIORITY_DEFAULT, null, (source, result) => {
            try {
              ;(source as Gio.OutputStream).write_all_finish(result)
            } catch {
              // The read side observes the supervisor closing and exits.
            }
            resolve()
          })
        })
      )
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
      if (this.started) {
        this.started = false
        this.release()
      }
    }
  },
)

const application = new ColorsApplication()
exit(await application.runAsync(programArgs))
