import assert from "node:assert/strict"
import test from "node:test"

import { HyprlandEventStream } from "../src/services/hyprland/EventStream.ts"
import { HyprlandEventMonitor } from "../src/services/hyprland/HyprlandEventMonitor.ts"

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
    assert.ok(task)
    task.cancelled = true
    task.callback()
  }
}

class FakeConnector {
  constructor() {
    this.attempts = []
    this.pending = []
    this.cancelled = 0
  }

  cancelPending() {
    this.cancelled += 1
  }

  connect(path, handlers) {
    this.attempts.push({ path, handlers })
    return new Promise((resolve, reject) => {
      this.pending.push({ resolve, reject, handlers })
    })
  }

  accept(index = this.pending.length - 1) {
    const pending = this.pending[index]
    const connection = {
      closed: false,
      close() {
        this.closed = true
      },
    }
    pending.resolve(connection)
    return { connection, handlers: pending.handlers }
  }
}

test("event stream handles complete, split, and multiple events", () => {
  const stream = new HyprlandEventStream()
  assert.deepEqual(
    stream.push('hyprfluidglass>>{"event":"target.readiness"'),
    [],
  )
  assert.deepEqual(stream.push('}\nworkspace>>2\nhgsglass>>{"kind":"heartbeat"}\n'), [
    {
      kind: "fluid-glass",
      source: "hyprfluidglass",
      signal: "readiness",
    },
    {
      kind: "fluid-glass",
      source: "hgsglass",
      signal: "liveness",
    },
  ])
})

test("malformed irrelevant events are ignored while relevant uncertainty is surfaced", () => {
  const stream = new HyprlandEventStream()
  assert.deepEqual(stream.push("workspace>>not-json\n"), [])
  assert.deepEqual(stream.push("hyprfluidglass>>not-json\n"), [{
    kind: "fluid-glass-uncertain",
    reason: "malformed-relevant-event",
  }])
})

test("event buffering is bounded and resets after overflow", () => {
  const stream = new HyprlandEventStream(64)
  assert.deepEqual(stream.push("x".repeat(65)), [{
    kind: "fluid-glass-uncertain",
    reason: "buffer-limit",
  }])
  assert.deepEqual(stream.push('hgsglass>>{"kind":"farewell"}\n'), [{
    kind: "fluid-glass",
    source: "hgsglass",
    signal: "farewell",
  }])
})

test("typed notifications never retain ownership tokens or raw payloads", () => {
  const stream = new HyprlandEventStream()
  const events = stream.push(
    'hyprfluidglass>>{"event":"target.readiness","token":"private-value"}\n',
  )
  assert.equal(JSON.stringify(events).includes("private-value"), false)
  assert.equal(JSON.stringify(events).includes("token"), false)
})

test("monitor reconnects with bounded backoff and cancels on stop", async () => {
  const scheduler = new ManualScheduler()
  const connector = new FakeConnector()
  const monitor = new HyprlandEventMonitor(connector, scheduler, 100, 250)
  const events = []
  monitor.subscribe((event) => events.push(event))
  monitor.start("/tmp/nested/.socket2.sock")
  assert.equal(connector.attempts.length, 1)
  const first = connector.accept()
  await Promise.resolve()
  assert.equal(monitor.connectionState, "connected")

  first.handlers.onClose()
  assert.equal(monitor.connectionState, "disconnected")
  assert.equal(scheduler.tasks.at(-1).delayMs, 100)
  scheduler.runNext()
  assert.equal(connector.attempts.length, 2)
  connector.pending.at(-1).reject(new Error("still unavailable"))
  await Promise.resolve()
  await Promise.resolve()
  assert.equal(scheduler.tasks.at(-1).delayMs, 200)
  scheduler.runNext()
  assert.equal(connector.attempts.length, 3)
  connector.pending.at(-1).reject(new Error("still unavailable"))
  await Promise.resolve()
  await Promise.resolve()
  assert.equal(scheduler.tasks.at(-1).delayMs, 250)

  monitor.stop()
  assert.equal(monitor.connectionState, "stopped")
  assert.equal(
    scheduler.tasks.filter(({ cancelled }) => !cancelled).length,
    0,
  )
  assert.equal(events.some(({ kind, state }) =>
    kind === "connection" && state === "disconnected"), true)
})

test("late socket callbacks have no effect after shutdown", async () => {
  const scheduler = new ManualScheduler()
  const connector = new FakeConnector()
  const monitor = new HyprlandEventMonitor(connector, scheduler)
  const events = []
  monitor.subscribe((event) => events.push(event))
  monitor.start("/tmp/nested/.socket2.sock")
  const pending = connector.pending[0]
  monitor.stop()
  pending.resolve({ close() {} })
  await Promise.resolve()
  pending.handlers.onData('hgsglass>>{"kind":"readiness"}\n')
  pending.handlers.onClose()
  assert.equal(monitor.connectionState, "stopped")
  assert.equal(events.some(({ kind }) => kind === "fluid-glass"), false)
  assert.equal(connector.cancelled >= 1, true)
})
