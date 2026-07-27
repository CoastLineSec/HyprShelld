export interface ScheduledTask {
  cancel(): void
}

export interface FluidGlassScheduler {
  schedule(delayMs: number, callback: () => void): ScheduledTask
}

export interface FluidGlassClock {
  nowMs(): number
}
