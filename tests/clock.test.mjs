import assert from "node:assert/strict"
import test from "node:test"

import {
  ClockService,
  formatBarTime,
  formatVerticalBarTime,
} from "../src/services/time/ClockService.ts"

class ManualScheduler {
  constructor() {
    this.tasks = []
  }

  schedule(delayMs, callback) {
    const task = {
      delayMs,
      callback,
      cancelled: false,
      cancel() {
        this.cancelled = true
      },
    }
    this.tasks.push(task)
    return task
  }

  runNext() {
    const task = this.tasks.find(({ cancelled }) => !cancelled)
    assert.ok(task, "expected a clock timer")
    task.cancelled = true
    task.callback()
  }

  active() {
    return this.tasks.filter(({ cancelled }) => !cancelled)
  }
}

function harness(initial) {
  const scheduler = new ManualScheduler()
  const clock = {
    current: new Date(initial),
    now() {
      return new Date(this.current.getTime())
    },
  }
  const service = new ClockService(
    scheduler,
    clock,
    (value) => value.toISOString().slice(0, 16),
    (value) => Object.freeze({
      weekday: "Mon",
      month: "Jul",
      day: "27",
      time: value.toISOString().slice(11, 16),
      dayPeriod: "",
    }),
  )
  return { clock, scheduler, service }
}

test("formats the fixed date and minute structure without seconds", () => {
  const text = formatBarTime(
    new Date("2026-07-27T12:42:35Z"),
    "en-US",
  )
  assert.match(text, /^Mon, Jul 27 · \d{1,2}:42 (AM|PM)$/)
  assert.doesNotMatch(text, /:35/)
})

test("formats compact locale-aware vertical clock rows", () => {
  const value = new Date(2026, 6, 27, 20, 42, 35)
  assert.deepEqual(formatVerticalBarTime(value, "en-US"), {
    weekday: "Mon",
    month: "Jul",
    day: "27",
    time: "8:42",
    dayPeriod: "PM",
  })
  assert.deepEqual(formatVerticalBarTime(value, "en-GB"), {
    weekday: "Mon",
    month: "Jul",
    day: "27",
    time: "20:42",
    dayPeriod: "",
  })
})

test("publishes immediately and schedules the next minute boundary", () => {
  const { scheduler, service } = harness("2026-07-27T12:34:59.250Z")
  service.start()
  assert.deepEqual(service.status, {
    available: true,
    text: "2026-07-27T12:34",
    vertical: {
      weekday: "Mon",
      month: "Jul",
      day: "27",
      time: "12:34",
      dayPeriod: "",
    },
  })
  assert.equal(scheduler.active()[0].delayMs, 750)
})

test("recalculates each boundary to correct drift and clock jumps", () => {
  const { clock, scheduler, service } = harness(
    "2026-07-27T12:34:59.000Z",
  )
  const values = []
  service.subscribe(({ text }) => values.push(text))
  service.start()
  clock.current = new Date("2026-07-27T13:10:30.000Z")
  scheduler.runNext()
  assert.equal(service.status.text, "2026-07-27T13:10")
  assert.equal(scheduler.active()[0].delayMs, 30_000)

  clock.current = new Date("2026-07-27T12:00:00.000Z")
  scheduler.runNext()
  assert.equal(service.status.text, "2026-07-27T12:00")
  assert.equal(scheduler.active()[0].delayMs, 60_000)
  assert.ok(values.includes("2026-07-27T13:10"))
})

test("one service shares one timer across all subscribers", () => {
  const { scheduler, service } = harness("2026-07-27T12:00:00.000Z")
  const left = []
  const right = []
  service.subscribe((status) => left.push(status))
  service.subscribe((status) => right.push(status))
  service.start()
  service.start()
  assert.equal(scheduler.active().length, 1)
  assert.deepEqual(left.at(-1), right.at(-1))
})

test("shutdown cancels the timer and late callbacks cannot republish", () => {
  const { clock, scheduler, service } = harness(
    "2026-07-27T12:00:00.000Z",
  )
  const values = []
  service.subscribe((status) => values.push(status.text))
  service.start()
  const timer = scheduler.active()[0]
  service.stop()
  clock.current = new Date("2026-07-27T13:00:00.000Z")
  timer.callback()
  assert.equal(service.status.available, false)
  assert.equal(service.status.text, "Time unavailable")
  assert.equal(values.at(-1), "Time unavailable")
  assert.equal(scheduler.active().length, 0)
})
