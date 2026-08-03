import type {
  CancellationSignal,
  CommandRunner,
} from "../process/CommandRunner.ts"
import {
  parseMonitorAttachmentClients,
  parseMonitorWorkspaces,
} from "./protocol.ts"
import type {
  ActiveWorkspace,
  HyprlandClientState,
  HyprlandFailureCode,
  HyprlandResult,
  MonitorWorkspace,
} from "./types.ts"

function failureCode(kind: string): HyprlandFailureCode {
  return kind === "missing-executable"
    ? "missing-executable"
    : kind === "timeout"
      ? "timeout"
      : kind === "cancelled"
        ? "cancelled"
        : "command-failed"
}

export class HyprlandClient {
  private readonly runner: CommandRunner
  private readonly timeoutMs: number

  constructor(runner: CommandRunner, timeoutMs = 2_000) {
    this.runner = runner
    this.timeoutMs = timeoutMs
  }

  async monitorWorkspaces(
    signal?: CancellationSignal,
  ): Promise<HyprlandResult<readonly MonitorWorkspace[]>> {
    const command = await this.runner.run(
      ["hyprctl", "-j", "monitors"],
      { timeoutMs: this.timeoutMs, signal },
    )
    if (!command.ok) {
      return {
        ok: false,
        code: failureCode(command.kind),
        message: command.message,
      }
    }
    return parseMonitorWorkspaces(command.stdout)
  }

  async monitorAttachmentClients(
    signal?: CancellationSignal,
  ): Promise<HyprlandResult<readonly HyprlandClientState[]>> {
    const command = await this.runner.run(
      ["hyprctl", "-j", "clients"],
      { timeoutMs: this.timeoutMs, signal },
    )
    if (!command.ok) {
      return {
        ok: false,
        code: failureCode(command.kind),
        message: command.message,
      }
    }
    return parseMonitorAttachmentClients(command.stdout)
  }
}
