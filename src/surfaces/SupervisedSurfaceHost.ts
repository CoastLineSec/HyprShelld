import Gio from "gi://Gio?version=2.0"
import GLib from "gi://GLib?version=2.0"

import type { DiagnosticService } from "../diagnostics/DiagnosticService.ts"
import type {
  SurfaceHost,
  SurfaceHostConfiguration,
  SurfaceHostStatus,
} from "./SurfaceHost.ts"
import {
  LineAssembler,
  SURFACE_REQUEST_TIMEOUT_MS,
  decideSurfaceRestart,
  encodeMessage,
  parseSurfaceMessage,
  type SupervisorMessage,
  type SurfaceMessage,
  type SurfaceProcessHealth,
  type SurfaceProcessState,
} from "./protocol.ts"

const INSTALLED_SURFACES_EXECUTABLE = "/usr/libexec/hyprshelld/hyprshelld-surfaces"
const CHANNEL_CHUNK_BYTES = 65_536
const STOP_TIMEOUT_MS = 2_000

type SurfaceResult = Extract<SurfaceMessage, { type: "result" }>

// Resolves the surfaces executable beside the running launcher first so a
// repository build supervises its own child rather than an installed one.
export function resolveSurfacesExecutable(): string {
  const runtimeDir = GLib.getenv("HYPRSHELLD_RUNTIME_DIR")
  if (runtimeDir) {
    const sibling = GLib.build_filenamev([runtimeDir, "hyprshelld-surfaces"])
    if (GLib.file_test(sibling, GLib.FileTest.IS_EXECUTABLE)) {
      return sibling
    }
  }
  return INSTALLED_SURFACES_EXECUTABLE
}

export interface SupervisedSurfaceHostOptions {
  readonly executable: string
  readonly diagnostics: DiagnosticService
}

// Runs the surfaces in a supervised child process.
//
// The supervisor keeps configuration, IPC and keybinds; this class owns only
// the child's lifetime. A surfaces fault therefore costs the panels and
// nothing else, and the shell keeps answering while the child is restarted.
export class SupervisedSurfaceHost implements SurfaceHost {
  private readonly executable: string
  private readonly diagnostics: DiagnosticService
  private readonly assembler = new LineAssembler()
  private readonly pending = new Map<
    number,
    {
      resolve: (result: SurfaceResult | null) => void
      timeoutSource: number
    }
  >()

  private child: Gio.Subprocess | null = null
  private stdin: Gio.OutputStream | null = null
  private configuration: SurfaceHostConfiguration | null = null
  private state: SurfaceProcessState = "stopped"
  private restarts = 0
  private lastExitStatus: number | null = null
  private recentFailures: number[] = []
  private restartSource = 0
  private stopping = false
  private writeQueue: Promise<void> = Promise.resolve()
  private generation = 0
  private failedGeneration: number | null = null
  private nextRequestId = 1

  constructor(options: SupervisedSurfaceHostOptions) {
    this.executable = options.executable
    this.diagnostics = options.diagnostics
  }

  // Asks the child and waits, rather than reading a snapshot it pushed. A
  // child that is absent, restarting or wedged answers null within the
  // timeout instead of stalling the caller.
  async getStatus(): Promise<SurfaceHostStatus | null> {
    if (!this.child) return null
    const result = await this.request({
      type: "status",
      id: this.nextRequestId,
    })
    return result?.status ?? null
  }

  private request(
    message: Extract<SupervisorMessage, { id: number }>,
  ): Promise<SurfaceResult | null> {
    const id = this.nextRequestId++
    const generation = this.generation
    const request = { ...message, id } as SupervisorMessage
    return new Promise((resolve) => {
      const timeoutSource = GLib.timeout_add(
        GLib.PRIORITY_DEFAULT,
        SURFACE_REQUEST_TIMEOUT_MS,
        () => {
          this.pending.delete(id)
          this.diagnostics.warning(
            "surfaces-request-timeout",
            "The surfaces process did not answer in time",
            { request: message.type },
          )
          resolve(null)
          this.failCurrentChild(
            generation,
            "surfaces-unresponsive",
            "The surfaces process was terminated after it stopped answering",
            { request: message.type },
          )
          return GLib.SOURCE_REMOVE
        },
      )
      this.pending.set(id, { resolve, timeoutSource })
      this.send(request)
    })
  }

  private settle(id: number, result: SurfaceResult): void {
    const entry = this.pending.get(id)
    if (!entry) return
    this.pending.delete(id)
    GLib.source_remove(entry.timeoutSource)
    entry.resolve(result)
  }

  private abandonPending(): void {
    for (const [id, entry] of this.pending) {
      GLib.source_remove(entry.timeoutSource)
      entry.resolve(null)
      this.pending.delete(id)
    }
  }

  get health(): SurfaceProcessHealth {
    return {
      state: this.state,
      restarts: this.restarts,
      lastExitStatus: this.lastExitStatus,
    }
  }

  async start(configuration: SurfaceHostConfiguration): Promise<void> {
    this.configuration = configuration
    this.stopping = false
    this.spawn()
  }

  async apply(configuration: SurfaceHostConfiguration): Promise<void> {
    this.configuration = configuration
    if (!this.child) return
    const result = await this.request({
      type: "configure",
      id: 0,
      configuration,
    })
    if (!result) {
      throw new Error("The surfaces process did not acknowledge configuration")
    }
    if (result.error) throw new Error(result.error)
  }

  async stop(): Promise<void> {
    this.stopping = true
    if (this.restartSource !== 0) {
      GLib.source_remove(this.restartSource)
      this.restartSource = 0
    }
    this.abandonPending()
    const child = this.child
    if (!child) {
      this.state = "stopped"
      return
    }
    this.send({ type: "stop" })
    // Closing stdin is the child's end-of-stream signal, so it exits even if
    // it never processed the stop message.
    try {
      this.stdin?.close(null)
    } catch {
      // Already closed; the wait below still settles.
    }
    await new Promise<void>((resolve) => {
      let settled = false
      const finish = () => {
        if (settled) return
        settled = true
        resolve()
      }
      const timeoutSource = GLib.timeout_add(
        GLib.PRIORITY_DEFAULT,
        STOP_TIMEOUT_MS,
        () => {
          try {
            child.force_exit()
          } catch {
            // The process exited between the timeout and this callback.
          }
          finish()
          return GLib.SOURCE_REMOVE
        },
      )
      child.wait_async(null, () => {
        if (!settled) GLib.source_remove(timeoutSource)
        finish()
      })
    })
    this.child = null
    this.stdin = null
    this.state = "stopped"
  }

  private spawn(): void {
    const generation = ++this.generation
    try {
      const child = Gio.Subprocess.new(
        [this.executable],
        Gio.SubprocessFlags.STDIN_PIPE | Gio.SubprocessFlags.STDOUT_PIPE,
      )
      this.child = child
      this.stdin = child.get_stdin_pipe()
      this.assembler.reset()
      this.writeQueue = Promise.resolve()
      this.failedGeneration = null
      this.state = "starting"

      const stdout = child.get_stdout_pipe()
      if (stdout) this.readChunk(stdout, generation)
      child.wait_async(null, (source, result) => {
        try {
          ;(source as Gio.Subprocess).wait_finish(result)
        } catch {
          // Treated the same as any other exit below.
        }
        if (generation !== this.generation) return
        this.onChildExit(child)
      })

      if (this.configuration) {
        void this.request({
          type: "configure",
          id: 0,
          configuration: this.configuration,
        })
      }
    } catch (error) {
      this.state = "failed"
      this.diagnostics.error(
        "surfaces-spawn-failed",
        "The surfaces process could not be started",
        { message: error instanceof Error ? error.message : String(error) },
      )
    }
  }

  // Reads raw chunks rather than lines. A status payload is far larger than
  // Gio.DataInputStream's 4 KB buffer, and a line-oriented read that cannot
  // span its buffer stalls the reader — which fills the pipe and blocks the
  // child's next write, freezing it with no exit for the supervisor to see.
  private readChunk(stream: Gio.InputStream, generation: number): void {
    stream.read_bytes_async(
      CHANNEL_CHUNK_BYTES,
      GLib.PRIORITY_DEFAULT,
      null,
      (source, result) => {
        if (generation !== this.generation) return
        let bytes: GLib.Bytes | null = null
        try {
          bytes = (source as Gio.InputStream).read_bytes_finish(result)
        } catch (error) {
          this.diagnostics.error(
            "surfaces-channel-failed",
            "The surfaces channel could not be read",
            {
              message:
                error instanceof Error ? error.message : String(error),
            },
          )
          this.failCurrentChild(
            generation,
            "surfaces-channel-unusable",
            "The surfaces process was terminated after its channel failed",
          )
          return
        }
        const data = bytes?.get_data()
        if (!data || data.length === 0) {
          this.failCurrentChild(
            generation,
            "surfaces-channel-closed",
            "The surfaces process was terminated after its status channel closed",
          )
          return
        }
        for (const line of this.assembler.pushBytes(data)) {
          this.handle(line)
        }
        this.readChunk(stream, generation)
      },
    )
  }

  private handle(line: string): void {
    const message = parseSurfaceMessage(line)
    if (!message) {
      this.diagnostics.warning(
        "surfaces-message-invalid",
        "A surfaces message could not be understood and was ignored",
      )
      return
    }
    if (message.type === "ready") {
      this.state = "running"
      return
    }
    this.state = "running"
    if (message.error) {
      this.diagnostics.warning(
        "surfaces-request-failed",
        "The surfaces process reported a failed request",
        { message: message.error },
      )
    }
    this.settle(message.id, message)
  }

  private failCurrentChild(
    generation: number,
    code: string,
    message: string,
    context: Readonly<Record<string, unknown>> = {},
  ): void {
    if (
      this.stopping ||
      generation !== this.generation ||
      this.failedGeneration === generation ||
      !this.child
    ) return
    this.failedGeneration = generation
    this.diagnostics.error(code, message, context)
    try {
      this.child.force_exit()
    } catch {
      // Its wait callback either already ran or will observe the exit.
    }
  }

  private onChildExit(child: Gio.Subprocess): void {
    if (this.child !== child) return
    this.lastExitStatus = child.get_if_exited()
      ? child.get_exit_status()
      : child.get_if_signaled()
        ? 128 + child.get_term_sig()
        : null
    this.child = null
    this.stdin = null
    this.failedGeneration = null
    // Nothing will answer these now.
    this.abandonPending()

    if (this.stopping) {
      this.state = "stopped"
      return
    }

    const decision = decideSurfaceRestart(
      this.recentFailures,
      GLib.get_monotonic_time() / 1000,
    )
    this.recentFailures = [...decision.recentFailures]

    if (decision.action === "give-up") {
      this.state = "failed"
      this.diagnostics.error(
        "surfaces-restart-limit-reached",
        "The surfaces process failed repeatedly and will not be restarted",
        {
          restarts: this.restarts,
          lastExitStatus: this.lastExitStatus,
        },
      )
      return
    }

    const delay = decision.delayMs
    this.state = "restarting"
    this.restarts += 1
    this.diagnostics.warning(
      "surfaces-restarting",
      "The surfaces process exited and is being restarted",
      { lastExitStatus: this.lastExitStatus, delayMs: delay },
    )
    if (delay === 0) {
      this.spawn()
      return
    }
    this.restartSource = GLib.timeout_add(GLib.PRIORITY_DEFAULT, delay, () => {
      this.restartSource = 0
      if (!this.stopping) this.spawn()
      return GLib.SOURCE_REMOVE
    })
  }

  // Serialised asynchronous writes. A synchronous write to the child's stdin
  // blocks the supervisor's main loop if the child ever stops reading, which
  // would take down IPC and keybinds — the exact coupling this split removes.
  private send(message: SupervisorMessage): void {
    const stream = this.stdin
    if (!stream) return
    const generation = this.generation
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
              } catch (error) {
                this.failCurrentChild(
                  generation,
                  "surfaces-channel-write-failed",
                  "The surfaces process was terminated after its command channel failed",
                  {
                    message:
                      error instanceof Error
                        ? error.message
                        : String(error),
                  },
                )
              }
              resolve()
            },
          )
        }),
    )
  }
}
