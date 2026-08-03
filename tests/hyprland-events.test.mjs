import assert from "node:assert/strict"
import { readFileSync } from "node:fs"
import { dirname, join } from "node:path"
import test from "node:test"
import { fileURLToPath } from "node:url"

const projectRoot = dirname(dirname(fileURLToPath(import.meta.url)))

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
      kind: "workspace",
      signal: "workspace-changed",
    },
    {
      kind: "attachment",
      eventName: "workspace",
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
  assert.deepEqual(stream.push("irrelevant-without-separator\n"), [])
  assert.deepEqual(stream.push("workspace\n"), [{
    kind: "workspace-uncertain",
    reason: "malformed-relevant-event",
  }, {
    kind: "attachment-uncertain",
    reason: "malformed-relevant-event",
  }])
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
    }, {
      kind: "workspace-uncertain",
      reason: "buffer-limit",
    }, {
      kind: "attachment-uncertain",
      reason: "buffer-limit",
    }])
  assert.deepEqual(stream.push('hgsglass>>{"kind":"farewell"}\n'), [{
    kind: "fluid-glass",
    source: "hgsglass",
    signal: "farewell",
  }])
})

test("workspace and monitor events become typed refresh signals without payload retention", () => {
  const stream = new HyprlandEventStream()
  assert.deepEqual(
    stream.push(
      "workspacev2>>7,private-name\n" +
      "renameworkspace>>7,renamed\n" +
      "focusedmon>>DP-1,7\n" +
      "monitoraddedv2>>2,DP-2,private-description\n" +
      "monitorremoved>>DP-3\n",
    ),
    [
      { kind: "workspace", signal: "workspace-changed" },
      { kind: "attachment", eventName: "workspacev2" },
      { kind: "workspace", signal: "workspace-renamed" },
      { kind: "workspace", signal: "focused-monitor-changed" },
      { kind: "attachment", eventName: "focusedmon" },
      { kind: "workspace", signal: "monitors-changed" },
      { kind: "workspace", signal: "monitors-changed" },
      { kind: "attachment", eventName: "monitorremoved" },
    ],
  )
})

test("state-changing window events become attachment refresh signals without payload retention", () => {
  const stream = new HyprlandEventStream()
  assert.deepEqual(
    stream.push(
      "openwindow>>private-window-data\n" +
      "closewindow>>private-window-data\n" +
      "movewindowv2>>private-window-data\n" +
      "fullscreen>>1\n" +
      "changefloatingmode>>private-window-data\n" +
      "activewindow>>private-window-data\n" +
      "activewindowv2>>private-window-data\n" +
      "windowtitle>>private-window-data\n" +
      "irrelevant>>private-window-data\n",
    ),
    [
      { kind: "attachment", eventName: "openwindow" },
      { kind: "attachment", eventName: "closewindow" },
      { kind: "attachment", eventName: "movewindowv2" },
      { kind: "attachment", eventName: "fullscreen" },
      { kind: "attachment", eventName: "changefloatingmode" },
    ],
  )
  assert.equal(
    JSON.stringify(stream).includes("private-window-data"),
    false,
  )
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

test("the Gio connector treats its own cancellation as an orderly close", () => {
  // Source contract: the connector is GJS-bound, so its two load-bearing
  // rules are pinned here. A read ended by our own cancellable must report
  // onClose, and the cancellable must stay registered until close() so
  // cancelPending() reaches established reads, not just in-flight connects.
  const source = readFileSync(
    join(projectRoot, "src", "services", "hyprland", "GioEventConnector.ts"),
    "utf8",
  )
  assert.match(
    source,
    /const cancelled = cancellable\.is_cancelled\(\)[\s\S]*?if \(cancelled\) \{\s*\n\s*handlers\.onClose\(\)/,
  )
  assert.match(
    source,
    /const close = \(\): void => \{[\s\S]*?this\.pending\.delete\(cancellable\)/,
  )
  assert.doesNotMatch(
    source,
    /connect_async\(address, cancellable, \(source, result\) => \{\s*\n\s*this\.pending\.delete/,
  )
})
