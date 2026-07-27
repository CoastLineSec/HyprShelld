import type { DiagnosticService } from "../../diagnostics/DiagnosticService.ts"
import {
  CancellationController,
} from "../process/CommandRunner.ts"
import type { HyprlandClient } from "./HyprlandClient.ts"
import type { HyprlandStatus } from "./types.ts"

const INITIAL_STATUS: HyprlandStatus = Object.freeze({
  available: false,
  activeWorkspace: null,
  failure: null,
})

export class HyprlandService {
  private readonly client: HyprlandClient
  private readonly diagnostics: DiagnosticService
  private cancellation: CancellationController | null = null
  private serviceStatus: HyprlandStatus = INITIAL_STATUS

  constructor(client: HyprlandClient, diagnostics: DiagnosticService) {
    this.client = client
    this.diagnostics = diagnostics
  }

  get status(): HyprlandStatus {
    return this.serviceStatus
  }

  async start(): Promise<void> {
    this.stop()
    const cancellation = new CancellationController()
    this.cancellation = cancellation
    const result = await this.client.activeWorkspace(cancellation.signal)
    if (this.cancellation !== cancellation || cancellation.signal.cancelled) {
      return
    }
    if (result.ok) {
      this.serviceStatus = Object.freeze({
        available: true,
        activeWorkspace: result.value,
        failure: null,
      })
      this.diagnostics.info("hyprland-available", "Hyprland state adapter is available", {
        workspaceId: result.value.id,
        monitor: result.value.monitor,
      })
    } else {
      this.serviceStatus = Object.freeze({
        available: false,
        activeWorkspace: null,
        failure: Object.freeze({ code: result.code, message: result.message }),
      })
      this.diagnostics.warning(
        "hyprland-unavailable",
        "Hyprland state is temporarily unavailable",
        { code: result.code },
      )
    }
  }

  stop(): void {
    this.cancellation?.cancel()
    this.cancellation = null
  }
}
