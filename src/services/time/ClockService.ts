import type {
  FluidGlassScheduler as Scheduler,
  ScheduledTask,
} from "../fluidglass/scheduler.ts"
import type { BarClockView } from "../../bar/types.ts"

export interface WallClock {
  now(): Date
}

export type ClockFormatter = (value: Date) => string

export const SYSTEM_WALL_CLOCK: WallClock = Object.freeze({
  now: () => new Date(),
})

export const UNAVAILABLE_CLOCK: BarClockView = Object.freeze({
  available: false,
  text: "Time unavailable",
})

export function formatBarTime(
  value: Date,
  locale?: string | readonly string[],
): string {
  const date = new Intl.DateTimeFormat(locale, {
    weekday: "short",
    month: "short",
    day: "numeric",
  }).format(value)
  const time = new Intl.DateTimeFormat(locale, {
    hour: "numeric",
    minute: "2-digit",
  }).format(value)
  return `${date} · ${time}`
}

export class ClockService {
  private readonly scheduler: Scheduler
  private readonly clock: WallClock
  private readonly formatter: ClockFormatter
  private readonly listeners = new Set<(status: BarClockView) => void>()
  private timer: ScheduledTask | null = null
  private running = false
  private current: BarClockView = UNAVAILABLE_CLOCK

  constructor(
    scheduler: Scheduler,
    clock: WallClock = SYSTEM_WALL_CLOCK,
    formatter: ClockFormatter = (value) => formatBarTime(value),
  ) {
    this.scheduler = scheduler
    this.clock = clock
    this.formatter = formatter
  }

  get status(): BarClockView {
    return this.current
  }

  subscribe(listener: (status: BarClockView) => void): () => void {
    this.listeners.add(listener)
    listener(this.current)
    return () => this.listeners.delete(listener)
  }

  start(): void {
    if (this.running) return
    this.running = true
    this.update()
  }

  stop(): void {
    this.running = false
    this.timer?.cancel()
    this.timer = null
    this.setStatus(UNAVAILABLE_CLOCK)
  }

  private update(): void {
    if (!this.running) return
    const now = this.clock.now()
    const milliseconds = now.getTime()
    if (!Number.isFinite(milliseconds)) {
      this.setStatus(UNAVAILABLE_CLOCK)
      this.schedule(60_000)
      return
    }

    let text: string
    try {
      text = this.formatter(now)
    } catch {
      this.setStatus(UNAVAILABLE_CLOCK)
      this.schedule(60_000)
      return
    }
    this.setStatus(Object.freeze({
      available: text.length > 0,
      text: text || UNAVAILABLE_CLOCK.text,
    }))

    const remainder = ((milliseconds % 60_000) + 60_000) % 60_000
    this.schedule(60_000 - remainder)
  }

  private schedule(delayMs: number): void {
    this.timer?.cancel()
    this.timer = this.scheduler.schedule(Math.max(1, delayMs), () => {
      this.timer = null
      this.update()
    })
  }

  private setStatus(status: BarClockView): void {
    if (
      this.current.available === status.available &&
      this.current.text === status.text
    ) {
      return
    }
    this.current = status
    for (const listener of this.listeners) listener(status)
  }
}
