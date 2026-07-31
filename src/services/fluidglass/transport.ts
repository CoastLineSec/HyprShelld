import type { CancellationSignal, CommandRunner } from "../process/CommandRunner.ts"
import type { FluidGlassResult } from "./types.ts"
import { transportFailure } from "./protocol.ts"

export interface FluidGlassTransport {
  send(payload: string, signal?: CancellationSignal): Promise<FluidGlassResult<string>>
}

export class HyprctlFluidGlassTransport implements FluidGlassTransport {
  private readonly runner: CommandRunner
  private readonly instance: string
  private readonly timeoutMs: number

  constructor(runner: CommandRunner, instance: string, timeoutMs = 2_000) {
    this.runner = runner
    this.instance = instance
    this.timeoutMs = timeoutMs
  }

  async send(payload: string, signal?: CancellationSignal): Promise<FluidGlassResult<string>> {
    if (!this.instance) {
      return transportFailure(
        "transport-unavailable",
        "No Hyprland instance is selected",
      )
    }
    const result = await this.runner.run(
      [
        "hyprctl",
        "--instance",
        this.instance,
        "-j",
        "hyprfluidglass",
        payload,
      ],
      { timeoutMs: this.timeoutMs, signal },
    )
    if (result.ok) {
      if (result.stdout.trim().toLowerCase() === "unknown request") {
        return transportFailure(
          "transport-unavailable",
          "HyprFluidGlass is not loaded in the selected Hyprland instance",
        )
      }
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
