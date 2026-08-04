import GLib from "gi://GLib?version=2.0"

import type { DiagnosticService } from "../diagnostics/DiagnosticService.ts"
import type {
  ComponentApplyResult,
  ComponentHealth,
  SupervisedComponent,
} from "../supervision/Component.ts"
import { SupervisedProcess } from "../supervision/SupervisedProcess.ts"
import type { ColorsStateStore } from "./ColorsStateStore.ts"
import {
  COLORS_COMPONENT_ID,
  COLORS_PROTOCOL_VERSION,
  COLORS_REQUEST_TIMEOUT_MS,
  encodeColorsMessage,
  parseColorsWorkerMessage,
  type ColorsSupervisorMessage,
  type ColorsWorkerMessage,
} from "./protocol.ts"
import type { ColorsConfig, ColorsServiceStatus } from "./types.ts"

const INSTALLED_COLORS_EXECUTABLE =
  "/usr/libexec/hyprshelld/hyprshelld-colord"

type ColorsEvent = Extract<ColorsWorkerMessage, { type: "palette-published" }>

export function resolveColorsExecutable(): string {
  const runtimeDir = GLib.getenv("HYPRSHELLD_RUNTIME_DIR")
  if (runtimeDir) {
    const sibling = GLib.build_filenamev([runtimeDir, "hyprshelld-colord"])
    if (GLib.file_test(sibling, GLib.FileTest.IS_EXECUTABLE)) return sibling
  }
  return INSTALLED_COLORS_EXECUTABLE
}

export interface SupervisedColorsHostOptions {
  readonly executable: string
  readonly diagnostics: DiagnosticService
  readonly stateStore?: ColorsStateStore
}

/** Colors-specific retained state around the shared process supervisor. */
export class SupervisedColorsHost
  implements SupervisedComponent<ColorsConfig, ColorsServiceStatus>
{
  readonly id = COLORS_COMPONENT_ID
  private readonly process: SupervisedProcess<
    ColorsConfig,
    ColorsServiceStatus,
    ColorsEvent
  >
  private readonly diagnostics: DiagnosticService
  private readonly stateStore: ColorsStateStore | null
  private retainedStatus: ColorsServiceStatus | null = null
  private stateWriteQueue: Promise<void> = Promise.resolve()
  private readonly listeners = new Set<(status: ColorsServiceStatus) => void>()

  constructor(options: SupervisedColorsHostOptions) {
    this.diagnostics = options.diagnostics
    this.stateStore = options.stateStore ?? null
    this.process = new SupervisedProcess<
      ColorsConfig,
      ColorsServiceStatus,
      ColorsEvent
    >({
      id: this.id,
      kind: "service",
      executable: options.executable,
      diagnostics: options.diagnostics,
      protocol: {
        protocolVersion: COLORS_PROTOCOL_VERSION,
        requestTimeoutMs: COLORS_REQUEST_TIMEOUT_MS,
        parse: (line) => parseColorsWorkerMessage(line),
        encode: (message) =>
          encodeColorsMessage(message as ColorsSupervisorMessage),
        configure: (id, configurationGeneration, configuration) => ({
          type: "configure" as const,
          protocolVersion: COLORS_PROTOCOL_VERSION,
          id,
          configurationGeneration,
          configuration,
        }),
        status: (id) => ({
          type: "status" as const,
          protocolVersion: COLORS_PROTOCOL_VERSION,
          id,
        }),
        stop: () => ({
          type: "stop" as const,
          protocolVersion: COLORS_PROTOCOL_VERSION,
        }),
      },
      normalizeStatus: (status) => this.remember(status),
      event: (event) => this.remember(event.status),
    })
  }

  get health(): ComponentHealth {
    return this.process.health
  }

  async getStatus(): Promise<ColorsServiceStatus | null> {
    return (await this.process.getStatus()) ?? this.retained()
  }

  subscribe(listener: (status: ColorsServiceStatus) => void): () => void {
    this.listeners.add(listener)
    if (this.retainedStatus) listener(this.retainedStatus)
    return () => this.listeners.delete(listener)
  }

  async start(configuration: ColorsConfig): Promise<void> {
    try {
      const retained = await this.stateStore?.load()
      if (retained) this.retainedStatus = retained
    } catch (error) {
      this.diagnostics.warning(
        "colors-state-load-failed",
        "The saved HyprShellColord state could not be restored",
        { message: error instanceof Error ? error.message : String(error) },
      )
    }
    await this.process.start(configuration)
  }

  apply(configuration: ColorsConfig): Promise<ComponentApplyResult> {
    return this.process.apply(configuration)
  }

  restart(): Promise<void> {
    return this.process.restart()
  }

  async stop(): Promise<void> {
    await this.process.stop()
    await this.stateWriteQueue
  }

  private retained(): ColorsServiceStatus | null {
    if (!this.retainedStatus) return null
    return Object.freeze({
      ...this.retainedStatus,
      state: "retained" as const,
      fallbackReason:
        this.process.health.lastFailureCode ?? "service-unavailable",
    })
  }

  private remember(status: ColorsServiceStatus): ColorsServiceStatus {
    if (!status.snapshot || !status.darkValid || !status.lightValid) return status
    const previous = this.retainedStatus?.snapshot
    const previousState = this.retainedStatus?.state ?? null
    const same =
      previous?.bundle.generationFingerprint ===
      status.snapshot.bundle.generationFingerprint
    const normalized = Object.freeze({
      ...status,
      state: "published" as const,
      snapshot: Object.freeze({
        serviceGeneration: same
          ? previous.serviceGeneration
          : (previous?.serviceGeneration ?? 0) + 1,
        bundle: status.snapshot.bundle,
      }),
    })
    this.retainedStatus = normalized
    if (!same || status.state !== previousState) {
      for (const listener of this.listeners) listener(normalized)
    }
    if (this.stateStore && !same) {
      this.stateWriteQueue = this.stateWriteQueue
        .then(() => this.stateStore!.save(normalized))
        .catch((error: unknown) => {
          this.diagnostics.warning(
            "colors-state-save-failed",
            "The current HyprShellColord state could not be saved",
            { message: error instanceof Error ? error.message : String(error) },
          )
        })
    }
    return normalized
  }
}
