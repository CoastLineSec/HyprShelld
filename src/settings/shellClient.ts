import Gio from "gi://Gio?version=2.0"

import {
  runDaemonCommand,
  type ShellCommandOutcome,
} from "../application/controlClient.ts"

const DEFAULT_TIMEOUT_MS = 2_500

// Commands started before the window closed must not land after it. Every
// session-bus call is tied to this cancellable and the window cancels it on
// close.
let windowCancellable: Gio.Cancellable | null = null

export function armShellClientCancellable(): void {
  windowCancellable?.cancel()
  windowCancellable = new Gio.Cancellable()
}

export function cancelShellClient(): void {
  windowCancellable?.cancel()
  windowCancellable = null
}

/** Calls the daemon directly; inspection never starts a stopped service. */
export function runShellCommand(
  args: readonly string[],
  timeoutMs: number = DEFAULT_TIMEOUT_MS,
): Promise<ShellCommandOutcome> {
  return runDaemonCommand(args, {
    cancellable: windowCancellable,
    timeoutMs,
  })
}

export type { ShellCommandOutcome }
