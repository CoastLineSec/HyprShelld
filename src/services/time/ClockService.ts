import type {
  FluidGlassScheduler as Scheduler,
  ScheduledTask,
} from "../fluidglass/scheduler.ts"
import type { BarClockView } from "../../bar/types.ts"

export interface WallClock {
  now(): Date
}

export type ClockFormatter = (value: Date) => string
export type VerticalClockFormatter = (
  value: Date,
) => BarClockView["vertical"]

export const SYSTEM_WALL_CLOCK: WallClock = Object.freeze({
  now: () => new Date(),
})

export const UNAVAILABLE_CLOCK: BarClockView = Object.freeze({
  available: false,
  text: "Time unavailable",
  vertical: Object.freeze({
    weekday: "",
    month: "",
    day: "",
    time: "—",
    dayPeriod: "",
  }),
})

// Constructing an Intl.DateTimeFormat is the expensive part of formatting —
// each carries locale data — while the locale itself never changes within a
// session. One cache per option shape keeps the per-minute tick allocation
// free without changing a single formatted character.
const formatterCache = new Map<string, Intl.DateTimeFormat>()

function cachedFormatter(
  locale: string | readonly string[] | undefined,
  options: Intl.DateTimeFormatOptions,
): Intl.DateTimeFormat {
  const key = JSON.stringify([locale ?? null, options])
  let formatter = formatterCache.get(key)
  if (!formatter) {
    formatter = new Intl.DateTimeFormat(locale, options)
    formatterCache.set(key, formatter)
  }
  return formatter
}

function formattedPart(
  value: Date,
  locale: string | readonly string[] | undefined,
  options: Intl.DateTimeFormatOptions,
  type: Intl.DateTimeFormatPartTypes,
): string {
  return cachedFormatter(locale, options)
    .formatToParts(value)
    .find((part) => part.type === type)?.value ?? ""
}

export function formatVerticalBarTime(
  value: Date,
  locale?: string | readonly string[],
): BarClockView["vertical"] {
  const timeParts = cachedFormatter(locale, {
    hour: "numeric",
    minute: "2-digit",
  }).formatToParts(value)
  const dayPeriod = timeParts
    .find((part) => part.type === "dayPeriod")?.value ?? ""
  const time = timeParts
    .filter((part) => part.type !== "dayPeriod")
    .map((part) => part.value)
    .join("")
    .trim()

  return Object.freeze({
    weekday: formattedPart(
      value,
      locale,
      { weekday: "short" },
      "weekday",
    ),
    month: formattedPart(
      value,
      locale,
      { month: "short" },
      "month",
    ),
    day: formattedPart(value, locale, { day: "numeric" }, "day"),
    time,
    dayPeriod,
  })
}

export function formatBarTime(
  value: Date,
  locale?: string | readonly string[],
): string {
  const date = cachedFormatter(locale, {
    weekday: "short",
    month: "short",
    day: "numeric",
  }).format(value)
  const time = cachedFormatter(locale, {
    hour: "numeric",
    minute: "2-digit",
  }).format(value)
  return `${date} · ${time}`
}

export class ClockService {
  private readonly scheduler: Scheduler
  private readonly clock: WallClock
  private readonly formatter: ClockFormatter
  private readonly verticalFormatter: VerticalClockFormatter
  private readonly listeners = new Set<(status: BarClockView) => void>()
  private timer: ScheduledTask | null = null
  private running = false
  private current: BarClockView = UNAVAILABLE_CLOCK

  constructor(
    scheduler: Scheduler,
    clock: WallClock = SYSTEM_WALL_CLOCK,
    formatter: ClockFormatter = (value) => formatBarTime(value),
    verticalFormatter: VerticalClockFormatter = (value) =>
      formatVerticalBarTime(value),
  ) {
    this.scheduler = scheduler
    this.clock = clock
    this.formatter = formatter
    this.verticalFormatter = verticalFormatter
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
    let vertical: BarClockView["vertical"]
    try {
      text = this.formatter(now)
      vertical = this.verticalFormatter(now)
    } catch {
      this.setStatus(UNAVAILABLE_CLOCK)
      this.schedule(60_000)
      return
    }
    this.setStatus(Object.freeze({
      available: text.length > 0,
      text: text || UNAVAILABLE_CLOCK.text,
      vertical,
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
      this.current.text === status.text &&
      this.current.vertical.weekday === status.vertical.weekday &&
      this.current.vertical.month === status.vertical.month &&
      this.current.vertical.day === status.vertical.day &&
      this.current.vertical.time === status.vertical.time &&
      this.current.vertical.dayPeriod === status.vertical.dayPeriod
    ) {
      return
    }
    this.current = status
    for (const listener of this.listeners) listener(status)
  }
}
