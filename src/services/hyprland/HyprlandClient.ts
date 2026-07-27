import type {
  CancellationSignal,
  CommandRunner,
} from "../process/CommandRunner.ts"
import { parseActiveWorkspace } from "./protocol.ts"
import type { ActiveWorkspace, HyprlandResult } from "./types.ts"

export class HyprlandClient {
  private readonly runner: CommandRunner
  private readonly timeoutMs: number

  constructor(runner: CommandRunner, timeoutMs = 2_000) {
    this.runner = runner
    this.timeoutMs = timeoutMs
  }

  async activeWorkspace(
    signal?: CancellationSignal,
  ): Promise<HyprlandResult<ActiveWorkspace>> {
    const command = await this.runner.run(
      ["hyprctl", "-j", "activeworkspace"],
      { timeoutMs: this.timeoutMs, signal },
    )
    if (!command.ok) {
      const code =
        command.kind === "missing-executable"
          ? "missing-executable"
          : command.kind === "timeout"
            ? "timeout"
            : command.kind === "cancelled"
              ? "cancelled"
              : "command-failed"
      return { ok: false, code, message: command.message }
    }
    return parseActiveWorkspace(command.stdout)
  }
}
