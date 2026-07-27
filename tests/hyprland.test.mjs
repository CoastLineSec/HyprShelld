import assert from "node:assert/strict"
import test from "node:test"

import { DiagnosticService } from "../src/diagnostics/DiagnosticService.ts"
import { HyprlandClient } from "../src/services/hyprland/HyprlandClient.ts"
import { HyprlandService } from "../src/services/hyprland/HyprlandService.ts"
import {
  parseActiveWorkspace,
  parseMonitorWorkspaces,
} from "../src/services/hyprland/protocol.ts"
import { CancellationController } from "../src/services/process/CommandRunner.ts"

function monitorPayload(entries = [
  { name: "DP-1", focused: true, activeWorkspace: { id: 4, name: "4" } },
]) {
  return JSON.stringify(entries)
}

function runnerReturning(result) {
  return {
    calls: [],
    async run(argv, options) {
      this.calls.push({ argv, options })
      return typeof result === "function" ? result(this.calls.length) : result
    },
  }
}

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

  async runNext() {
    const task = this.tasks.find(({ cancelled }) => !cancelled)
    assert.ok(task, "expected a scheduled refresh")
    task.cancelled = true
    task.callback()
    await Promise.resolve()
    await Promise.resolve()
  }

  active() {
    return this.tasks.filter(({ cancelled }) => !cancelled)
  }
}

class FakeEvents {
  constructor() {
    this.listeners = new Set()
  }

  subscribe(listener) {
    this.listeners.add(listener)
    listener({ kind: "connection", state: "stopped" })
    return () => this.listeners.delete(listener)
  }

  emit(event) {
    for (const listener of this.listeners) listener(event)
  }
}

function serviceHarness(runner) {
  const scheduler = new ManualScheduler()
  const events = new FakeEvents()
  const records = []
  const service = new HyprlandService(
    new HyprlandClient(runner),
    new DiagnosticService("debug", (record) => records.push(record)),
    events,
    scheduler,
  )
  return { events, records, scheduler, service }
}

test("parses the typed subset of an active workspace response", () => {
  const result = parseActiveWorkspace(
    JSON.stringify({
      id: 4,
      name: "4",
      monitor: "DP-1",
      windows: 3,
      lastwindowtitle: "Private title is not retained",
    }),
  )
  assert.deepEqual(result, {
    ok: true,
    value: { id: 4, name: "4", monitor: "DP-1" },
  })
})

test("parses authoritative active workspaces per monitor", () => {
  const result = parseMonitorWorkspaces(monitorPayload([
    {
      name: "DP-1",
      focused: false,
      activeWorkspace: { id: 2, name: "docs" },
      description: "not retained",
    },
    {
      name: "HDMI-A-1",
      focused: true,
      activeWorkspace: { id: 7, name: "7" },
    },
  ]))
  assert.deepEqual(result, {
    ok: true,
    value: [
      { id: 2, name: "docs", monitor: "DP-1", focused: false },
      { id: 7, name: "7", monitor: "HDMI-A-1", focused: true },
    ],
  })
})

test("rejects malformed, duplicate, and incomplete monitor responses", () => {
  assert.equal(parseMonitorWorkspaces("{").code, "invalid-json")
  assert.equal(parseMonitorWorkspaces("{}").code, "invalid-response")
  assert.equal(
    parseMonitorWorkspaces(monitorPayload([
      { name: "DP-1", focused: true, activeWorkspace: { id: 1, name: "1" } },
      { name: "DP-1", focused: false, activeWorkspace: { id: 2, name: "2" } },
    ])).code,
    "invalid-response",
  )
  assert.equal(
    parseMonitorWorkspaces('[{"name":"DP-1","focused":true}]').code,
    "invalid-response",
  )
})

test("invokes structured monitor state as an argument vector without a shell", async () => {
  const runner = runnerReturning({
    ok: true,
    stdout: monitorPayload(),
    stderr: "",
    exitCode: 0,
  })
  const client = new HyprlandClient(runner, 1234)
  const result = await client.monitorWorkspaces()
  assert.equal(result.ok, true)
  assert.deepEqual(runner.calls[0].argv, ["hyprctl", "-j", "monitors"])
  assert.equal(runner.calls[0].options.timeoutMs, 1234)
  assert.equal(runner.calls[0].argv.includes("sh"), false)
  assert.equal(runner.calls[0].argv.includes("-c"), false)
})

for (const [kind, expected] of [
  ["missing-executable", "missing-executable"],
  ["nonzero-exit", "command-failed"],
  ["timeout", "timeout"],
  ["cancelled", "cancelled"],
  ["spawn-error", "command-failed"],
]) {
  test(`classifies ${kind} command failures`, async () => {
    const runner = runnerReturning({
      ok: false,
      kind,
      message: kind,
      stdout: "",
      stderr: "",
      exitCode: kind === "nonzero-exit" ? 1 : null,
    })
    const result = await new HyprlandClient(runner).monitorWorkspaces()
    assert.equal(result.ok, false)
    assert.equal(result.code, expected)
  })
}

test("cancellation signals notify once and remain cancelled", () => {
  const controller = new CancellationController()
  let calls = 0
  controller.signal.subscribe(() => {
    calls += 1
  })
  controller.cancel()
  controller.cancel()
  controller.signal.subscribe(() => {
    calls += 1
  })
  assert.equal(controller.signal.cancelled, true)
  assert.equal(calls, 2)
})

test("service exposes authoritative focused and per-monitor state", async () => {
  const runner = runnerReturning({
    ok: true,
    stdout: monitorPayload([
      { name: "DP-1", focused: false, activeWorkspace: { id: 2, name: "docs" } },
      { name: "DP-2", focused: true, activeWorkspace: { id: 8, name: "8" } },
    ]),
    stderr: "",
    exitCode: 0,
  })
  const { records, service } = serviceHarness(runner)
  await service.start()
  assert.equal(service.status.available, true)
  assert.equal(service.status.activeWorkspace.monitor, "DP-2")
  assert.equal(service.status.workspaces[0].name, "docs")
  assert.equal(records.at(-1).code, "hyprland-available")
})

test("workspace event bursts coalesce into one authoritative refresh", async () => {
  const runner = runnerReturning({
    ok: true,
    stdout: monitorPayload(),
    stderr: "",
    exitCode: 0,
  })
  const { events, scheduler, service } = serviceHarness(runner)
  await service.start()
  events.emit({ kind: "workspace", signal: "workspace-changed" })
  events.emit({ kind: "workspace", signal: "workspace-renamed" })
  events.emit({ kind: "workspace", signal: "focused-monitor-changed" })
  assert.equal(scheduler.active().length, 1)
  await scheduler.runNext()
  assert.equal(runner.calls.length, 2)
})

test("workspace rename refreshes the monitor-owned display state", async () => {
  const responses = [
    monitorPayload([
      { name: "DP-1", focused: true, activeWorkspace: { id: 4, name: "4" } },
    ]),
    monitorPayload([
      { name: "DP-1", focused: true, activeWorkspace: { id: 4, name: "docs" } },
    ]),
  ]
  const runner = runnerReturning((call) => ({
    ok: true,
    stdout: responses[call - 1],
    stderr: "",
    exitCode: 0,
  }))
  const { events, scheduler, service } = serviceHarness(runner)
  await service.start()
  events.emit({ kind: "workspace", signal: "workspace-renamed" })
  await scheduler.runNext()
  assert.equal(service.status.workspaces[0].name, "docs")
})

test("focused-monitor events refresh the authoritative active workspace", async () => {
  const responses = [
    monitorPayload([
      { name: "DP-1", focused: true, activeWorkspace: { id: 1, name: "1" } },
      { name: "DP-2", focused: false, activeWorkspace: { id: 8, name: "8" } },
    ]),
    monitorPayload([
      { name: "DP-1", focused: false, activeWorkspace: { id: 1, name: "1" } },
      { name: "DP-2", focused: true, activeWorkspace: { id: 8, name: "8" } },
    ]),
  ]
  const runner = runnerReturning((call) => ({
    ok: true,
    stdout: responses[call - 1],
    stderr: "",
    exitCode: 0,
  }))
  const { events, scheduler, service } = serviceHarness(runner)
  await service.start()
  events.emit({ kind: "workspace", signal: "focused-monitor-changed" })
  await scheduler.runNext()
  assert.equal(service.status.activeWorkspace.monitor, "DP-2")
  assert.equal(service.status.activeWorkspace.id, 8)
})

test("disconnect fails closed and reconnect refreshes authoritative state", async () => {
  const runner = runnerReturning({
    ok: true,
    stdout: monitorPayload(),
    stderr: "",
    exitCode: 0,
  })
  const { events, scheduler, service } = serviceHarness(runner)
  await service.start()
  events.emit({ kind: "connection", state: "disconnected" })
  assert.equal(service.status.available, false)
  assert.deepEqual(service.status.workspaces, [])
  events.emit({ kind: "connection", state: "connected" })
  await scheduler.runNext()
  assert.equal(service.status.available, true)
  assert.equal(runner.calls.length, 2)
})

test("an invalid authoritative response clears stale workspace state", async () => {
  const results = [
    {
      ok: true,
      stdout: monitorPayload(),
      stderr: "",
      exitCode: 0,
    },
    {
      ok: true,
      stdout: "{}",
      stderr: "",
      exitCode: 0,
    },
  ]
  const runner = runnerReturning((call) => results[call - 1])
  const { events, scheduler, service } = serviceHarness(runner)
  await service.start()
  events.emit({ kind: "workspace", signal: "workspace-changed" })
  await scheduler.runNext()
  assert.equal(service.status.available, false)
  assert.equal(service.status.failure.code, "invalid-response")
  assert.deepEqual(service.status.workspaces, [])
})

test("temporary command failure shows unavailable state and retries", async () => {
  const results = [
    {
      ok: true,
      stdout: monitorPayload(),
      stderr: "",
      exitCode: 0,
    },
    {
      ok: false,
      kind: "timeout",
      message: "timed out",
      stdout: "",
      stderr: "",
      exitCode: null,
    },
    {
      ok: true,
      stdout: monitorPayload([
        { name: "DP-1", focused: true, activeWorkspace: { id: 9, name: "new" } },
      ]),
      stderr: "",
      exitCode: 0,
    },
  ]
  const runner = runnerReturning((call) => results[call - 1])
  const { events, scheduler, service } = serviceHarness(runner)
  await service.start()
  events.emit({ kind: "workspace-uncertain", reason: "malformed-relevant-event" })
  await scheduler.runNext()
  assert.equal(service.status.available, false)
  assert.equal(service.status.failure.code, "timeout")
  assert.equal(scheduler.active()[0].delayMs, 100)
  await scheduler.runNext()
  assert.equal(service.status.available, true)
  assert.equal(service.status.activeWorkspace.name, "new")
})

test("a stale probe cannot overwrite a newer start", async () => {
  const pending = []
  const runner = {
    run(_argv, options) {
      return new Promise((resolve) => pending.push({ resolve, options }))
    },
  }
  const { service } = serviceHarness(runner)
  const first = service.start()
  const second = service.start()
  pending[1].resolve({
    ok: true,
    stdout: monitorPayload([
      { name: "DP-2", focused: true, activeWorkspace: { id: 2, name: "new" } },
    ]),
    stderr: "",
    exitCode: 0,
  })
  await second
  pending[0].resolve({
    ok: true,
    stdout: monitorPayload([
      { name: "DP-1", focused: true, activeWorkspace: { id: 1, name: "stale" } },
    ]),
    stderr: "",
    exitCode: 0,
  })
  await first
  assert.equal(service.status.activeWorkspace.name, "new")
})

test("stopping a pending refresh rejects the late response", async () => {
  let resolveRun
  const runner = {
    run(_argv, options) {
      return new Promise((resolve) => {
        resolveRun = resolve
        options.signal.subscribe(() =>
          resolve({
            ok: false,
            kind: "cancelled",
            message: "cancelled",
            stdout: "",
            stderr: "",
            exitCode: null,
          }),
        )
      })
    },
  }
  const { service } = serviceHarness(runner)
  const pending = service.start()
  service.stop()
  await pending
  assert.equal(service.status.available, false)
  assert.deepEqual(service.status.workspaces, [])
  assert.equal(typeof resolveRun, "function")
})
