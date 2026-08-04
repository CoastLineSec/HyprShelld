import GLib from "gi://GLib?version=2.0"

import type { DiagnosticService } from "../diagnostics/DiagnosticService.ts"
import { SupervisedProcess } from "../supervision/SupervisedProcess.ts"
import type {
  ComponentApplyResult,
  ComponentHealth,
  SupervisedComponent,
} from "../supervision/Component.ts"
import type {
  SurfaceHost,
  SurfaceHostConfiguration,
  SurfaceHostStatus,
} from "./SurfaceHost.ts"
import {
  COMPONENT_PROTOCOL_VERSION,
  SURFACE_COMPONENT_ID,
  SURFACE_REQUEST_TIMEOUT_MS,
  encodeMessage,
  parseSurfaceMessage,
  type SupervisorMessage,
} from "./protocol.ts"

const INSTALLED_SURFACES_EXECUTABLE =
  "/usr/libexec/hyprshelld/hyprshelld-surfaces"

export function resolveSurfacesExecutable(): string {
  const runtimeDir = GLib.getenv("HYPRSHELLD_RUNTIME_DIR")
  if (runtimeDir) {
    const sibling = GLib.build_filenamev([runtimeDir, "hyprshelld-surfaces"])
    if (GLib.file_test(sibling, GLib.FileTest.IS_EXECUTABLE)) return sibling
  }
  return INSTALLED_SURFACES_EXECUTABLE
}

export interface SupervisedSurfaceHostOptions {
  readonly executable: string
  readonly diagnostics: DiagnosticService
}

// Dash owns its GTK and Fluid Glass lifecycle; the common supervisor owns only
// its process, command channel, configuration generations and recovery.
export class SupervisedSurfaceHost
  implements
    SurfaceHost,
    SupervisedComponent<SurfaceHostConfiguration, SurfaceHostStatus>
{
  readonly id = SURFACE_COMPONENT_ID
  private readonly process: SupervisedProcess<
    SurfaceHostConfiguration,
    SurfaceHostStatus,
    never
  >

  constructor(options: SupervisedSurfaceHostOptions) {
    this.process = new SupervisedProcess<
      SurfaceHostConfiguration,
      SurfaceHostStatus,
      never
    >({
      id: this.id,
      kind: "presentation",
      executable: options.executable,
      diagnostics: options.diagnostics,
      protocol: {
        protocolVersion: COMPONENT_PROTOCOL_VERSION,
        requestTimeoutMs: SURFACE_REQUEST_TIMEOUT_MS,
        parse: (line) => parseSurfaceMessage(line),
        encode: (message) => encodeMessage(message as SupervisorMessage),
        configure: (id, configurationGeneration, configuration) => ({
          type: "configure" as const,
          protocolVersion: COMPONENT_PROTOCOL_VERSION,
          id,
          configurationGeneration,
          configuration,
        }),
        status: (id) => ({
          type: "status" as const,
          protocolVersion: COMPONENT_PROTOCOL_VERSION,
          id,
        }),
        stop: () => ({
          type: "stop" as const,
          protocolVersion: COMPONENT_PROTOCOL_VERSION,
        }),
      },
    })
  }

  get health(): ComponentHealth {
    return this.process.health
  }

  getStatus(): Promise<SurfaceHostStatus | null> {
    return this.process.getStatus()
  }

  start(configuration: SurfaceHostConfiguration): Promise<void> {
    return this.process.start(configuration)
  }

  apply(configuration: SurfaceHostConfiguration): Promise<ComponentApplyResult> {
    return this.process.apply(configuration)
  }

  restart(): Promise<void> {
    return this.process.restart()
  }

  stop(): Promise<void> {
    return this.process.stop()
  }
}
