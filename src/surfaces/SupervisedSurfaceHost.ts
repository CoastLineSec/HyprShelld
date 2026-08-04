import Gio from "gi://Gio?version=2.0"
import GLib from "gi://GLib?version=2.0"

import type { DiagnosticService } from "../diagnostics/DiagnosticService.ts"
import type {
  ComponentApplyResult,
  ComponentHealth,
  ComponentState,
  SupervisedComponent,
} from "../supervision/Component.ts"
import { decideComponentRestart } from "../supervision/restartPolicy.ts"
import type {
  SurfaceHost,
  SurfaceHostConfiguration,
  SurfaceHostStatus,
} from "./SurfaceHost.ts"
import {
  COMPONENT_PROTOCOL_VERSION,
  LineAssembler,
  SURFACE_COMPONENT_ID,
  SURFACE_REQUEST_TIMEOUT_MS,
  encodeMessage,
  parseSurfaceMessage,
  type SupervisorMessage,
  type SurfaceMessage,
} from "./protocol.ts"

const INSTALLED_SURFACES_EXECUTABLE =
  "/usr/libexec/hyprshelld/hyprshelld-surfaces"
const CHANNEL_CHUNK_BYTES = 65_536
const STOP_TIMEOUT_MS = 2_000
const HELLO_TIMEOUT_MS = 2_000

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

// Runs the current Dash presentation runtime in a supervised child process.
//
// The control plane owns configuration and local commands. The child owns the
// GTK surfaces and their timing-sensitive Fluid Glass lifecycle. Process
// readiness is not inferred from spawn: the component becomes operational only
// after its protocol is negotiated and its latest configuration is applied.
export class SupervisedSurfaceHost
  implements
    SurfaceHost,
    SupervisedComponent<SurfaceHostConfiguration, SurfaceHostStatus>
{
  readonly id = SURFACE_COMPONENT_ID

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
  private state: ComponentState = "stopped"
  private restarts = 0
  private lastExitStatus: number | null = null
  private lastFailureCode: string | null = null
  private recentFailures: number[] = []
  private restartSource = 0
  private nextRestartDelayMs: number | null = null
  private helloTimeoutSource = 0
  private stopping = false
  private writeQueue: Promise<void> = Promise.resolve()
  private configurationQueue: Promise<void> = Promise.resolve()
  private processGeneration = 0
  private failedProcessGeneration: number | null = null
  private desiredConfigurationGeneration = 0
  private appliedConfigurationGeneration = 0
  private negotiatedProtocolVersion: number | null = null
  private nextRequestId = 1

  constructor(options: SupervisedSurfaceHostOptions) {
    this.executable = options.executable
    this.diagnostics = options.diagnostics
  }

  get health(): ComponentHealth {
    return {
      id: this.id,
      kind: "presentation",
      state: this.state,
      restarts: this.restarts,
      lastExitStatus: this.lastExitStatus,
      lastFailureCode: this.lastFailureCode,
      desiredConfigurationGeneration: this.desiredConfigurationGeneration,
      appliedConfigurationGeneration: this.appliedConfigurationGeneration,
      protocolVersion: this.negotiatedProtocolVersion,
      nextRestartDelayMs: this.nextRestartDelayMs,
    }
  }

  // A negotiated worker can report its live presentation while a newer
  // configuration is applying. Component health separately exposes that the
  // desired generation is not operational yet.
  async getStatus(): Promise<SurfaceHostStatus | null> {
    if (!this.child || this.negotiatedProtocolVersion === null) return null
    if (this.state !== "operational" && this.state !== "configuring") {
      return null
    }
    const result = await this.request({
      type: "status",
      protocolVersion: COMPONENT_PROTOCOL_VERSION,
      id: 0,
    })
    return result?.status ?? null
  }

  async start(configuration: SurfaceHostConfiguration): Promise<void> {
    this.configuration = configuration
    this.desiredConfigurationGeneration += 1
    this.stopping = false
    this.spawn()
  }

  async apply(
    configuration: SurfaceHostConfiguration,
  ): Promise<ComponentApplyResult> {
    this.configuration = configuration
    const requestedGeneration = ++this.desiredConfigurationGeneration
    if (!this.child || this.negotiatedProtocolVersion === null) return "queued"

    await this.queueLatestConfiguration(this.processGeneration)
    return this.appliedConfigurationGeneration >= requestedGeneration
      ? "applied"
      : "queued"
  }

  async restart(): Promise<void> {
    if (this.stopping) return
    if (this.restartSource !== 0) {
      GLib.source_remove(this.restartSource)
      this.restartSource = 0
    }
    this.recentFailures = []
    this.nextRestartDelayMs = null
    this.lastFailureCode = null
    this.replaceCurrentChild()
  }

  async stop(): Promise<void> {
    this.stopping = true
    this.clearScheduledSources()
    this.abandonPending()
    const child = this.child
    if (!child) {
      this.state = "stopped"
      return
    }
    this.send({
      type: "stop",
      protocolVersion: COMPONENT_PROTOCOL_VERSION,
    })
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
    this.negotiatedProtocolVersion = null
    this.appliedConfigurationGeneration = 0
    this.state = "stopped"
  }

  private request(
    message: Extract<SupervisorMessage, { id: number }>,
  ): Promise<SurfaceResult | null> {
    const id = this.nextRequestId++
    const processGeneration = this.processGeneration
    const request = { ...message, id } as SupervisorMessage
    return new Promise((resolve) => {
      const timeoutSource = GLib.timeout_add(
        GLib.PRIORITY_DEFAULT,
        SURFACE_REQUEST_TIMEOUT_MS,
        () => {
          this.pending.delete(id)
          this.diagnostics.warning(
            "component-request-timeout",
            "A supervised component did not answer in time",
            { component: this.id, request: message.type },
          )
          resolve(null)
          this.failCurrentChild(
            processGeneration,
            "component-unresponsive",
            "A supervised component was terminated after it stopped answering",
            { component: this.id, request: message.type },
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

  private spawn(): void {
    const processGeneration = ++this.processGeneration
    try {
      const child = Gio.Subprocess.new(
        [this.executable],
        Gio.SubprocessFlags.STDIN_PIPE | Gio.SubprocessFlags.STDOUT_PIPE,
      )
      this.child = child
      this.stdin = child.get_stdin_pipe()
      this.assembler.reset()
      this.writeQueue = Promise.resolve()
      this.configurationQueue = Promise.resolve()
      this.failedProcessGeneration = null
      this.negotiatedProtocolVersion = null
      this.appliedConfigurationGeneration = 0
      this.nextRestartDelayMs = null
      this.state = "starting"

      const stdout = child.get_stdout_pipe()
      if (stdout) this.readChunk(stdout, processGeneration)
      child.wait_async(null, (source, result) => {
        try {
          ;(source as Gio.Subprocess).wait_finish(result)
        } catch {
          // Treated the same as any other exit below.
        }
        if (processGeneration !== this.processGeneration) return
        this.onChildExit(child)
      })

      this.helloTimeoutSource = GLib.timeout_add(
        GLib.PRIORITY_DEFAULT,
        HELLO_TIMEOUT_MS,
        () => {
          this.helloTimeoutSource = 0
          this.failCurrentChild(
            processGeneration,
            "component-handshake-timeout",
            "A supervised component did not negotiate its protocol in time",
            { component: this.id },
          )
          return GLib.SOURCE_REMOVE
        },
      )
    } catch (error) {
      this.state = "failed"
      this.lastFailureCode = "component-spawn-failed"
      this.diagnostics.error(
        "component-spawn-failed",
        "A supervised component could not be started",
        {
          component: this.id,
          message: error instanceof Error ? error.message : String(error),
        },
      )
      this.scheduleRestart()
    }
  }

  private queueLatestConfiguration(processGeneration: number): Promise<void> {
    const queued = this.configurationQueue.then(() =>
      this.configureLatest(processGeneration),
    )
    this.configurationQueue = queued.catch(() => undefined)
    return queued
  }

  private async configureLatest(processGeneration: number): Promise<void> {
    if (
      processGeneration !== this.processGeneration ||
      !this.child ||
      !this.configuration ||
      this.negotiatedProtocolVersion === null ||
      this.appliedConfigurationGeneration >=
        this.desiredConfigurationGeneration
    ) {
      return
    }

    const configuration = this.configuration
    const configurationGeneration = this.desiredConfigurationGeneration
    this.state = "configuring"
    const result = await this.request({
      type: "configure",
      protocolVersion: COMPONENT_PROTOCOL_VERSION,
      id: 0,
      configurationGeneration,
      configuration,
    })
    if (processGeneration !== this.processGeneration || !result) return
    if (result.error) {
      this.lastFailureCode = "component-configuration-failed"
      this.diagnostics.error(
        "component-configuration-failed",
        "A supervised component rejected its configuration",
        { component: this.id, message: result.error },
      )
      this.failCurrentChild(
        processGeneration,
        "component-configuration-failed",
        "A supervised component was terminated after configuration failed",
        { component: this.id },
      )
      return
    }
    if (result.appliedConfigurationGeneration !== configurationGeneration) {
      this.failCurrentChild(
        processGeneration,
        "component-protocol-invalid",
        "A supervised component acknowledged the wrong configuration generation",
        {
          component: this.id,
          expected: configurationGeneration,
          received: result.appliedConfigurationGeneration ?? null,
        },
      )
      return
    }

    this.appliedConfigurationGeneration = configurationGeneration
    if (
      this.appliedConfigurationGeneration ===
      this.desiredConfigurationGeneration
    ) {
      this.state = "operational"
      return
    }
    await this.configureLatest(processGeneration)
  }

  // Reads raw chunks rather than lines. Status payloads can exceed the small
  // default line buffers used by Gio.DataInputStream.
  private readChunk(stream: Gio.InputStream, processGeneration: number): void {
    stream.read_bytes_async(
      CHANNEL_CHUNK_BYTES,
      GLib.PRIORITY_DEFAULT,
      null,
      (source, result) => {
        if (processGeneration !== this.processGeneration) return
        let bytes: GLib.Bytes | null = null
        try {
          bytes = (source as Gio.InputStream).read_bytes_finish(result)
        } catch (error) {
          this.failCurrentChild(
            processGeneration,
            "component-channel-unusable",
            "A supervised component was terminated after its channel failed",
            {
              component: this.id,
              message: error instanceof Error ? error.message : String(error),
            },
          )
          return
        }
        const data = bytes?.get_data()
        if (!data || data.length === 0) {
          this.failCurrentChild(
            processGeneration,
            "component-channel-closed",
            "A supervised component was terminated after its channel closed",
            { component: this.id },
          )
          return
        }
        for (const line of this.assembler.pushBytes(data)) this.handle(line)
        this.readChunk(stream, processGeneration)
      },
    )
  }

  private handle(line: string): void {
    const message = parseSurfaceMessage(line)
    if (!message) {
      this.diagnostics.warning(
        "component-message-invalid",
        "A supervised component message could not be understood",
        { component: this.id },
      )
      return
    }
    if (message.type === "hello") {
      if (this.negotiatedProtocolVersion !== null) {
        this.failCurrentChild(
          this.processGeneration,
          "component-protocol-invalid",
          "A supervised component sent more than one protocol greeting",
          { component: this.id },
        )
        return
      }
      if (this.helloTimeoutSource !== 0) {
        GLib.source_remove(this.helloTimeoutSource)
        this.helloTimeoutSource = 0
      }
      this.negotiatedProtocolVersion = message.protocolVersion
      this.state = "configuring"
      void this.queueLatestConfiguration(this.processGeneration)
      return
    }
    if (message.error) {
      this.diagnostics.warning(
        "component-request-failed",
        "A supervised component reported a failed request",
        { component: this.id, message: message.error },
      )
    }
    this.settle(message.id, message)
  }

  private failCurrentChild(
    processGeneration: number,
    code: string,
    message: string,
    context: Readonly<Record<string, unknown>> = {},
  ): void {
    if (
      this.stopping ||
      processGeneration !== this.processGeneration ||
      this.failedProcessGeneration === processGeneration ||
      !this.child
    ) {
      return
    }
    this.failedProcessGeneration = processGeneration
    this.state = "failed"
    this.lastFailureCode = code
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
    this.failedProcessGeneration = null
    this.negotiatedProtocolVersion = null
    this.appliedConfigurationGeneration = 0
    if (this.helloTimeoutSource !== 0) {
      GLib.source_remove(this.helloTimeoutSource)
      this.helloTimeoutSource = 0
    }
    this.abandonPending()

    if (this.stopping) {
      this.state = "stopped"
      return
    }
    this.lastFailureCode ??= "component-exited"
    this.scheduleRestart()
  }

  private scheduleRestart(): void {
    const decision = decideComponentRestart(
      this.recentFailures,
      GLib.get_monotonic_time() / 1000,
    )
    this.recentFailures = [...decision.recentFailures]

    if (decision.action === "give-up") {
      this.state = "failed"
      this.nextRestartDelayMs = null
      this.lastFailureCode = "component-restart-limit-reached"
      this.diagnostics.error(
        "component-restart-limit-reached",
        "A supervised component failed repeatedly and will not be restarted",
        {
          component: this.id,
          restarts: this.restarts,
          lastExitStatus: this.lastExitStatus,
        },
      )
      return
    }

    const delay = decision.delayMs
    this.state = "restarting"
    this.nextRestartDelayMs = delay
    this.restarts += 1
    this.diagnostics.warning(
      "component-restarting",
      "A supervised component exited and is being restarted",
      { component: this.id, lastExitStatus: this.lastExitStatus, delayMs: delay },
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

  private replaceCurrentChild(): void {
    this.clearScheduledSources()
    this.abandonPending()
    const child = this.child
    this.child = null
    this.stdin = null
    this.negotiatedProtocolVersion = null
    this.appliedConfigurationGeneration = 0
    if (child) {
      try {
        child.force_exit()
      } catch {
        // The next spawn is independent of an already-exited child.
      }
    }
    this.state = "restarting"
    this.spawn()
  }

  private clearScheduledSources(): void {
    if (this.restartSource !== 0) {
      GLib.source_remove(this.restartSource)
      this.restartSource = 0
    }
    if (this.helloTimeoutSource !== 0) {
      GLib.source_remove(this.helloTimeoutSource)
      this.helloTimeoutSource = 0
    }
    this.nextRestartDelayMs = null
  }

  // Serialised asynchronous writes keep a stopped child from blocking the
  // daemon main loop and therefore its command interface.
  private send(message: SupervisorMessage): void {
    const stream = this.stdin
    if (!stream) return
    const processGeneration = this.processGeneration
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
                  processGeneration,
                  "component-channel-write-failed",
                  "A supervised component was terminated after its command channel failed",
                  {
                    component: this.id,
                    message:
                      error instanceof Error ? error.message : String(error),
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
