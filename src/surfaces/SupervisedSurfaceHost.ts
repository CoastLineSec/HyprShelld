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
  SURFACE_RESTART_BURST_LIMIT,
  SURFACE_RESTART_BURST_WINDOW_MS,
  encodeMessage,
  parseSurfaceMessage,
  surfaceRestartDelayMs,
  type SupervisorMessage,
  type SurfaceProcessHealth,
  type SurfaceProcessState,
} from "./protocol.ts"

const INSTALLED_SURFACES_EXECUTABLE = "/usr/libexec/hgs/hgs-surfaces"
const CHANNEL_CHUNK_BYTES = 65_536

// Resolves the surfaces executable beside the running launcher first so a
// repository build supervises its own child rather than an installed one.
export function resolveSurfacesExecutable(): string {
  const runtimeDir = GLib.getenv("HGS_RUNTIME_DIR")
  if (runtimeDir) {
    const sibling = GLib.build_filenamev([runtimeDir, "hgs-surfaces"])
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
      resolve: (status: SurfaceHostStatus | null) => void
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
    return this.request({ type: "status", id: this.nextRequestId })
  }

  private request(
    message: Extract<SupervisorMessage, { id: number }>,
  ): Promise<SurfaceHostStatus | null> {
    const id = this.nextRequestId++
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
          return GLib.SOURCE_REMOVE
        },
      )
      this.pending.set(id, { resolve, timeoutSource })
      this.send(request)
    })
  }

  private settle(id: number, status: SurfaceHostStatus | null): void {
    const entry = this.pending.get(id)
    if (!entry) return
    this.pending.delete(id)
    GLib.source_remove(entry.timeoutSource)
    entry.resolve(status)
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
    await this.request({ type: "configure", id: 0, configuration })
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
      child.wait_async(null, () => resolve())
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
          return
        }
        const data = bytes?.get_data()
        if (!data || data.length === 0) return
        for (const line of this.assembler.push(
          new TextDecoder().decode(data),
        )) {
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
    this.settle(message.id, message.status ?? null)
  }

  private onChildExit(child: Gio.Subprocess): void {
    if (this.child !== child) return
    this.lastExitStatus = child.get_exit_status()
    this.child = null
    this.stdin = null
    // Nothing will answer these now.
    this.abandonPending()

    if (this.stopping) {
      this.state = "stopped"
      return
    }

    const now = GLib.get_monotonic_time() / 1000
    this.recentFailures = this.recentFailures.filter(
      (at) => now - at < SURFACE_RESTART_BURST_WINDOW_MS,
    )
    this.recentFailures.push(now)

    if (this.recentFailures.length > SURFACE_RESTART_BURST_LIMIT) {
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

    const delay = surfaceRestartDelayMs(this.recentFailures.length - 1)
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
    const payload = new GLib.Bytes(
      new TextEncoder().encode(encodeMessage(message)),
    )
    this.writeQueue = this.writeQueue.then(
      () =>
        new Promise<void>((resolve) => {
          stream.write_bytes_async(
            payload,
            GLib.PRIORITY_DEFAULT,
            null,
            (source, result) => {
              try {
                ;(source as Gio.OutputStream).write_bytes_finish(result)
              } catch {
                // The child is gone; its exit handler applies the policy.
              }
              resolve()
            },
          )
        }),
    )
  }
}
