import GLib from "gi://GLib?version=2.0"
import { timeout } from "ags/time"

import type {
  FluidGlassClock,
  FluidGlassScheduler,
  ScheduledTask,
} from "./scheduler.ts"

export const AGS_MONOTONIC_CLOCK: FluidGlassClock = Object.freeze({
  nowMs: () => Math.floor(GLib.get_monotonic_time() / 1_000),
})

export class AgsScheduler implements FluidGlassScheduler {
  schedule(delayMs: number, callback: () => void): ScheduledTask {
    const timer = timeout(Math.max(1, Math.round(delayMs)), callback)
    return { cancel: () => timer.cancel() }
  }
}
