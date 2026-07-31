import type { CancellationSignal } from "../process/CommandRunner.ts"
import {
  parseCapabilities,
  parseClose,
  parseHeartbeat,
  parseInspection,
  parseReplacement,
  parseSession,
  parseStatus,
} from "./protocol.ts"
import type { FluidGlassTransport } from "./transport.ts"
import type {
  FluidGlassCapabilities,
  FluidGlassProtocolClient,
  FluidGlassReadiness,
  FluidGlassRuntimeStatus,
  FluidGlassReplacement,
  FluidGlassResult,
  FluidGlassSession,
} from "./types.ts"

export class FluidGlassClient implements FluidGlassProtocolClient {
  private readonly transport: FluidGlassTransport
  private requestNumber = 0

  constructor(transport: FluidGlassTransport) {
    this.transport = transport
  }

  capabilities(signal?: CancellationSignal): Promise<FluidGlassResult<FluidGlassCapabilities>> {
    return this.request({ operation: "capabilities" }, parseCapabilities, signal)
  }

  runtimeStatus(signal?: CancellationSignal): Promise<FluidGlassResult<FluidGlassRuntimeStatus>> {
    return this.request({ operation: "status" }, parseStatus, signal)
  }

  openSession(signal?: CancellationSignal): Promise<FluidGlassResult<FluidGlassSession>> {
    return this.request(
      { operation: "session.open", client_id: "hyprglassshell", mode: "client" },
      parseSession,
      signal,
    )
  }

  replaceSession(
    session: FluidGlassSession,
    replacement: FluidGlassReplacement,
    signal?: CancellationSignal,
  ) {
    return this.request(
      {
        operation: "session.replace",
        session_id: session.sessionId,
        token: session.token,
        generation: replacement.generation,
        materials: replacement.materials,
        targets: replacement.targets,
        ...(replacement.handoffs
          ? { handoffs: replacement.handoffs }
          : {}),
        ...(replacement.visibility_transitions
          ? {
              visibility_transitions:
                replacement.visibility_transitions,
            }
          : {}),
      },
      parseReplacement,
      signal,
    )
  }

  heartbeat(session: FluidGlassSession, signal?: CancellationSignal) {
    return this.request(
      {
        operation: "session.heartbeat",
        session_id: session.sessionId,
        token: session.token,
        generation: session.generation,
      },
      parseHeartbeat,
      signal,
    )
  }

  inspectTarget(
    session: FluidGlassSession,
    targetId: string,
    signal?: CancellationSignal,
  ): Promise<FluidGlassResult<FluidGlassReadiness>> {
    return this.request(
      {
        operation: "target.inspect",
        session_id: session.sessionId,
        token: session.token,
        target_id: targetId,
      },
      parseInspection,
      signal,
    )
  }

  closeSession(session: FluidGlassSession, signal?: CancellationSignal) {
    return this.request(
      {
        operation: "session.close",
        session_id: session.sessionId,
        token: session.token,
      },
      parseClose,
      signal,
    )
  }

  private async request<T>(
    body: Readonly<Record<string, unknown>>,
    parser: (payload: string) => FluidGlassResult<T>,
    signal?: CancellationSignal,
  ): Promise<FluidGlassResult<T>> {
    const payload = JSON.stringify({
      version: 2,
      ...body,
      request_id: `hgs-${++this.requestNumber}`,
    })
    const response = await this.transport.send(payload, signal)
    return response.ok ? parser(response.value) : response
  }
}
