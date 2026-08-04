import GLib from "gi://GLib?version=2.0"

import type { DiagnosticService } from "../diagnostics/DiagnosticService.ts"
import type {
  ComponentApplyResult,
  ComponentHealth,
  SupervisedComponent,
} from "../supervision/Component.ts"
import { SupervisedProcess } from "../supervision/SupervisedProcess.ts"
import {
  THEME_COMPONENT_ID,
  THEME_PROTOCOL_VERSION,
  THEME_REQUEST_TIMEOUT_MS,
  encodeThemeMessage,
  parseThemeWorkerMessage,
  type ThemeSupervisorMessage,
  type ThemeWorkerMessage,
} from "./protocol.ts"
import {
  type ThemeServiceConfiguration,
  type ThemeServiceStatus,
} from "./types.ts"

const INSTALLED_THEME_EXECUTABLE =
  "/usr/libexec/hyprshelld/hyprshelld-themed"

type ThemeEvent = Extract<ThemeWorkerMessage, { type: "theme-published" }>

export function resolveThemeExecutable(): string {
  const runtimeDir = GLib.getenv("HYPRSHELLD_RUNTIME_DIR")
  if (runtimeDir) {
    const sibling = GLib.build_filenamev([runtimeDir, "hyprshelld-themed"])
    if (GLib.file_test(sibling, GLib.FileTest.IS_EXECUTABLE)) return sibling
  }
  return INSTALLED_THEME_EXECUTABLE
}

export class SupervisedThemeHost
  implements SupervisedComponent<ThemeServiceConfiguration, ThemeServiceStatus>
{
  readonly id = THEME_COMPONENT_ID
  private readonly process: SupervisedProcess<
    ThemeServiceConfiguration,
    ThemeServiceStatus,
    ThemeEvent
  >
  private current: ThemeServiceStatus | null = null
  private readonly listeners = new Set<(status: ThemeServiceStatus) => void>()

  constructor(options: Readonly<{ executable: string; diagnostics: DiagnosticService }>) {
    this.process = new SupervisedProcess<
      ThemeServiceConfiguration,
      ThemeServiceStatus,
      ThemeEvent
    >({
      id: this.id,
      kind: "service",
      executable: options.executable,
      diagnostics: options.diagnostics,
      protocol: {
        protocolVersion: THEME_PROTOCOL_VERSION,
        requestTimeoutMs: THEME_REQUEST_TIMEOUT_MS,
        parse: (line) => parseThemeWorkerMessage(line),
        encode: (message) => encodeThemeMessage(message as ThemeSupervisorMessage),
        configure: (id, configurationGeneration, configuration) => ({
          type: "configure" as const,
          protocolVersion: THEME_PROTOCOL_VERSION,
          id,
          configurationGeneration,
          configuration,
        }),
        status: (id) => ({
          type: "status" as const,
          protocolVersion: THEME_PROTOCOL_VERSION,
          id,
        }),
        stop: () => ({
          type: "stop" as const,
          protocolVersion: THEME_PROTOCOL_VERSION,
        }),
      },
      normalizeStatus: (status) => this.remember(status),
      event: (event) => this.publish(event.status),
    })
  }

  get health(): ComponentHealth {
    return this.process.health
  }

  async getStatus(): Promise<ThemeServiceStatus | null> {
    return (await this.process.getStatus()) ?? this.current
  }

  subscribe(listener: (status: ThemeServiceStatus) => void): () => void {
    this.listeners.add(listener)
    if (this.current) listener(this.current)
    return () => this.listeners.delete(listener)
  }

  start(configuration: ThemeServiceConfiguration): Promise<void> {
    return this.process.start(configuration)
  }

  apply(configuration: ThemeServiceConfiguration): Promise<ComponentApplyResult> {
    return this.process.apply(configuration)
  }

  restart(): Promise<void> {
    return this.process.restart()
  }

  stop(): Promise<void> {
    return this.process.stop()
  }

  private remember(status: ThemeServiceStatus): ThemeServiceStatus {
    this.current = status
    return status
  }

  private publish(status: ThemeServiceStatus): ThemeServiceStatus {
    this.current = status
    for (const listener of this.listeners) listener(status)
    return status
  }
}
