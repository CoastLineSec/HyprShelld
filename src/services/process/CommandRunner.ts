export type CommandFailureKind =
  | "missing-executable"
  | "nonzero-exit"
  | "timeout"
  | "cancelled"
  | "spawn-error"

export type CommandResult =
  | Readonly<{
      ok: true
      stdout: string
      stderr: string
      exitCode: number
    }>
  | Readonly<{
      ok: false
      kind: CommandFailureKind
      message: string
      stdout: string
      stderr: string
      exitCode: number | null
    }>

export interface CancellationSignal {
  readonly cancelled: boolean
  subscribe(listener: () => void): () => void
}

export interface CommandOptions {
  readonly timeoutMs: number
  readonly signal?: CancellationSignal
}

export interface CommandRunner {
  run(
    argv: readonly string[],
    options: CommandOptions,
  ): Promise<CommandResult>
}

class MutableCancellationSignal implements CancellationSignal {
  private listeners = new Set<() => void>()
  cancelled = false

  subscribe(listener: () => void): () => void {
    if (this.cancelled) {
      listener()
      return () => undefined
    }
    this.listeners.add(listener)
    return () => this.listeners.delete(listener)
  }

  cancel(): void {
    if (this.cancelled) {
      return
    }
    this.cancelled = true
    for (const listener of this.listeners) {
      listener()
    }
    this.listeners.clear()
  }
}

export class CancellationController {
  private readonly mutableSignal = new MutableCancellationSignal()
  readonly signal: CancellationSignal = this.mutableSignal

  cancel(): void {
    this.mutableSignal.cancel()
  }
}
