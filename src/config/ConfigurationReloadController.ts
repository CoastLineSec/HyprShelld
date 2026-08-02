import type { ConfigLoadResult } from "./types.ts"

export interface ConfigurationReloadHooks {
  load(): Promise<ConfigLoadResult>
  apply(result: ConfigLoadResult): Promise<void>
  applied(result: ConfigLoadResult): void
  rejected(result: ConfigLoadResult): void
  failed(error: unknown): void
}

export class ConfigurationReloadController {
  private pending = false
  private running: Promise<void> | null = null
  private readonly hooks: ConfigurationReloadHooks

  constructor(hooks: ConfigurationReloadHooks) {
    this.hooks = hooks
  }

  request(): Promise<void> {
    this.pending = true
    if (!this.running) {
      this.running = this.drain().finally(() => {
        this.running = null
        // A request can land after drain() has left its loop but before this
        // cleanup runs. It saw a live `running`, so nothing else will service
        // it — re-enter here or the reload is silently dropped.
        if (this.pending) void this.request()
      })
    }
    return this.running
  }

  private async drain(): Promise<void> {
    while (this.pending) {
      this.pending = false
      try {
        const result = await this.hooks.load()
        if (
          result.validity === "invalid" ||
          result.validity === "unsupported"
        ) {
          this.hooks.rejected(result)
          continue
        }
        await this.hooks.apply(result)
        this.hooks.applied(result)
      } catch (error) {
        this.hooks.failed(error)
      }
    }
  }
}
