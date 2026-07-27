import type { CancellationSignal, CommandRunner } from "../process/CommandRunner.ts"
import type { FluidGlassResult } from "./types.ts"
import { transportFailure } from "./protocol.ts"

export interface FluidGlassTransport {
  send(payload: string, signal?: CancellationSignal): Promise<FluidGlassResult<string>>
}

export class HyprctlFluidGlassTransport implements FluidGlassTransport {
  private readonly runner: CommandRunner
  private readonly timeoutMs: number

  constructor(runner: CommandRunner, timeoutMs = 2_000) {
    this.runner = runner
    this.timeoutMs = timeoutMs
  }

  async send(payload: string, signal?: CancellationSignal): Promise<FluidGlassResult<string>> {
    const result = await this.runner.run(
      ["hyprctl", "-j", "hyprfluidglass", payload],
      { timeoutMs: this.timeoutMs, signal },
    )
    if (result.ok) {
      return { ok: true, value: result.stdout }
    }
    const code =
      result.kind === "missing-executable"
        ? "transport-unavailable"
        : result.kind === "timeout"
          ? "transport-timeout"
          : result.kind === "cancelled"
            ? "transport-cancelled"
            : "transport-failed"
    return transportFailure(code, result.message)
  }
}
