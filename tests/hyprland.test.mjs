import assert from "node:assert/strict"
import test from "node:test"

import { DiagnosticService } from "../src/diagnostics/DiagnosticService.ts"
import { HyprlandClient } from "../src/services/hyprland/HyprlandClient.ts"
import { HyprlandService } from "../src/services/hyprland/HyprlandService.ts"
import {
  parseActiveWorkspace,
  parseMonitorAttachmentClients,
  parseMonitorWorkspaces,
} from "../src/services/hyprland/protocol.ts"
import { CancellationController } from "../src/services/process/CommandRunner.ts"

function monitorPayload(entries = [
  { name: "DP-1", focused: true, activeWorkspace: { id: 4, name: "4" } },
]) {
  return JSON.stringify(entries)
}

function clientPayload(entries = []) {
  return JSON.stringify(entries.map((entry) => ({
    workspace: { id: entry.workspaceId },
    fullscreen: entry.fullscreen,
    mapped: entry.mapped ?? true,
    hidden: entry.hidden ?? false,
    fullscreenClient: entry.fullscreenClient,
  })))
}

const EMPTY_CLIENT_RESULT = Object.freeze({
  ok: true,
  stdout: "[]",
  stderr: "",
  exitCode: 0,
})

function runnerReturning(result, clients = EMPTY_CLIENT_RESULT) {
  return {
    calls: [],
    monitorCalls: 0,
    clientCalls: 0,
    async run(argv, options) {
      this.calls.push({ argv, options })
      if (argv.at(-1) === "clients") {
        this.clientCalls += 1
        return typeof clients === "function"
          ? clients(this.clientCalls)
          : clients
      }
      this.monitorCalls += 1
      return typeof result === "function"
        ? result(this.monitorCalls)
        : result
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
    for (let index = 0; index < 8; index += 1) {
      await Promise.resolve()
    }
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

test("rejects malformed monitor responses and skips odd entries", () => {
  assert.equal(parseMonitorWorkspaces("{").code, "invalid-json")
  assert.equal(parseMonitorWorkspaces("{}").code, "invalid-response")
  // A duplicate or incomplete entry costs that entry alone; the other
  // monitors keep their workspace state.
  assert.deepEqual(
    parseMonitorWorkspaces(monitorPayload([
      { name: "DP-1", focused: true, activeWorkspace: { id: 1, name: "1" } },
      { name: "DP-1", focused: false, activeWorkspace: { id: 2, name: "2" } },
    ])),
    {
      ok: true,
      value: [{ id: 1, name: "1", monitor: "DP-1", focused: true }],
      skipped: 1,
    },
  )
  assert.deepEqual(
    parseMonitorWorkspaces(
      '[{"name":"DP-1","focused":true},' +
        '{"name":"DP-2","focused":false,' +
        '"activeWorkspace":{"id":3,"name":"3"}}]',
    ),
    {
      ok: true,
      value: [{ id: 3, name: "3", monitor: "DP-2", focused: false }],
      skipped: 1,
    },
  )
})

test("parses only the client fields needed for monitor attachment", () => {
  const result = parseMonitorAttachmentClients(JSON.stringify([
    {
      workspace: { id: 4, name: "private-name" },
      fullscreen: 1,
      fullscreenClient: 2,
      mapped: true,
      hidden: false,
      title: "not retained",
      monitor: 7,
    },
  ]))
  assert.deepEqual(result, {
    ok: true,
    value: [{
      workspaceId: 4,
      fullscreen: 1,
      mapped: true,
      hidden: false,
    }],
  })
  assert.equal(
    JSON.stringify(result).includes("fullscreenClient"),
    false,
  )
  assert.equal(parseMonitorAttachmentClients("{}").code, "invalid-response")
  // A window with a shape this parser does not understand — a future
  // fullscreen mode, a client mid-teardown — is skipped and counted rather
  // than disabling attachment for every monitor.
  assert.deepEqual(
    parseMonitorAttachmentClients(clientPayload([
      { workspaceId: 4, fullscreen: 3 },
      { workspaceId: 5, fullscreen: 1 },
    ])),
    {
      ok: true,
      value: [{
        workspaceId: 5,
        fullscreen: 1,
        mapped: true,
        hidden: false,
      }],
      skipped: 1,
    },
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

test("invokes structured client state as an argument vector without a shell", async () => {
  const runner = runnerReturning(EMPTY_CLIENT_RESULT, {
    ok: true,
    stdout: clientPayload([
      { workspaceId: 4, fullscreen: 1 },
    ]),
    stderr: "",
    exitCode: 0,
  })
  const client = new HyprlandClient(runner, 1234)
  const result = await client.monitorAttachmentClients()
  assert.equal(result.ok, true)
  assert.deepEqual(runner.calls[0].argv, ["hyprctl", "-j", "clients"])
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
  }, {
    ok: true,
    stdout: clientPayload([
      { workspaceId: 2, fullscreen: 1 },
      { workspaceId: 8, fullscreen: 2 },
    ]),
    stderr: "",
    exitCode: 0,
  })
  const { records, service } = serviceHarness(runner)
  await service.start()
  assert.equal(service.status.available, true)
  assert.equal(service.status.activeWorkspace.monitor, "DP-2")
  assert.equal(service.status.workspaces[0].name, "docs")
  assert.deepEqual(service.status.attachments, [
    {
      monitor: "DP-1",
      activeWorkspaceId: 2,
      attachment: "attached",
      workspaceState: "maximized",
      reason: "active-workspace-maximized",
    },
    {
      monitor: "DP-2",
      activeWorkspaceId: 8,
      attachment: "floating",
      workspaceState: "fullscreen",
      reason: "active-workspace-fullscreen",
    },
  ])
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
  assert.equal(runner.monitorCalls, 2)
  assert.equal(runner.clientCalls, 2)
})

test("attachment event bursts coalesce and irrelevant events do not refresh", async () => {
  const runner = runnerReturning({
    ok: true,
    stdout: monitorPayload(),
    stderr: "",
    exitCode: 0,
  })
  const { events, scheduler, service } = serviceHarness(runner)
  await service.start()
  events.emit({ kind: "fluid-glass", source: "hgsglass", signal: "liveness" })
  assert.equal(scheduler.active().length, 0)
  events.emit({ kind: "attachment", eventName: "fullscreen" })
  events.emit({ kind: "attachment", eventName: "openwindow" })
  events.emit({ kind: "attachment", eventName: "movewindowv2" })
  assert.equal(scheduler.active().length, 1)
  await scheduler.runNext()
  assert.equal(runner.monitorCalls, 2)
  assert.equal(runner.clientCalls, 2)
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
  assert.equal(runner.monitorCalls, 2)
  assert.equal(runner.clientCalls, 2)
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

test("client query failure preserves attachment state and a later refresh recovers", async () => {
  const runner = runnerReturning({
    ok: true,
    stdout: monitorPayload(),
    stderr: "",
    exitCode: 0,
  }, (call) => {
    if (call === 1) {
      return {
        ok: true,
        stdout: clientPayload([{ workspaceId: 4, fullscreen: 1 }]),
        stderr: "",
        exitCode: 0,
      }
    }
    if (call === 2) {
      return {
        ok: false,
        kind: "timeout",
        message: "timed out",
        stdout: "",
        stderr: "",
        exitCode: null,
      }
    }
    return {
      ok: true,
      stdout: clientPayload([{ workspaceId: 4, fullscreen: 0 }]),
      stderr: "",
      exitCode: 0,
    }
  })
  const { events, scheduler, service } = serviceHarness(runner)
  await service.start()
  assert.equal(service.status.attachments[0].attachment, "attached")

  events.emit({ kind: "attachment", eventName: "fullscreen" })
  await scheduler.runNext()
  assert.equal(service.status.available, false)
  assert.equal(service.status.attachments[0].attachment, "attached")

  await scheduler.runNext()
  assert.equal(service.status.available, true)
  assert.equal(service.status.attachments[0].attachment, "floating")
})

test("a newer refresh prevents stale attachment results from being applied", async () => {
  const pending = []
  let operationCount = 0
  let activeOperations = 0
  let maximumActiveOperations = 0
  const initialMonitor = {
    ok: true,
    stdout: monitorPayload(),
    stderr: "",
    exitCode: 0,
  }
  const runner = {
    run(argv) {
      operationCount += 1
      if (operationCount <= 2) {
        return Promise.resolve(
          argv.at(-1) === "clients"
            ? EMPTY_CLIENT_RESULT
            : initialMonitor,
        )
      }
      activeOperations += 1
      maximumActiveOperations = Math.max(
        maximumActiveOperations,
        activeOperations,
      )
      return new Promise((resolve) => {
        pending.push({
          command: argv.at(-1),
          resolve(result) {
            activeOperations -= 1
            resolve(result)
          },
        })
      })
    },
  }
  const { events, scheduler, service } = serviceHarness(runner)
  await service.start()

  events.emit({ kind: "attachment", eventName: "fullscreen" })
  await scheduler.runNext()
  assert.equal(pending.length, 2)
  events.emit({ kind: "attachment", eventName: "workspace" })

  pending.find(({ command }) => command === "monitors").resolve(initialMonitor)
  pending.find(({ command }) => command === "clients").resolve({
    ...EMPTY_CLIENT_RESULT,
    stdout: clientPayload([{ workspaceId: 4, fullscreen: 1 }]),
  })
  for (let index = 0; index < 8; index += 1) await Promise.resolve()
  assert.equal(service.status.attachments[0].attachment, "floating")

  await scheduler.runNext()
  const latest = pending.slice(2)
  assert.equal(latest.length, 2)
  latest.find(({ command }) => command === "monitors").resolve({
    ...initialMonitor,
    stdout: monitorPayload([]),
  })
  latest.find(({ command }) => command === "clients").resolve({
    ...EMPTY_CLIENT_RESULT,
    stdout: clientPayload([{ workspaceId: 4, fullscreen: 1 }]),
  })
  for (let index = 0; index < 8; index += 1) await Promise.resolve()

  assert.deepEqual(service.status.attachments, [])
  assert.equal(maximumActiveOperations, 2)
})

test("a stale probe cannot overwrite a newer start", async () => {
  const pending = []
  const runner = {
    run(argv, options) {
      return new Promise((resolve) => pending.push({
        command: argv.at(-1),
        resolve,
        options,
      }))
    },
  }
  const { service } = serviceHarness(runner)
  const first = service.start()
  const second = service.start()
  assert.deepEqual(pending.map(({ command }) => command), [
    "monitors",
    "clients",
    "monitors",
    "clients",
  ])
  pending[2].resolve({
    ok: true,
    stdout: monitorPayload([
      { name: "DP-2", focused: true, activeWorkspace: { id: 2, name: "new" } },
    ]),
    stderr: "",
    exitCode: 0,
  })
  pending[3].resolve(EMPTY_CLIENT_RESULT)
  await second
  pending[0].resolve({
    ok: true,
    stdout: monitorPayload([
      { name: "DP-1", focused: true, activeWorkspace: { id: 1, name: "stale" } },
    ]),
    stderr: "",
    exitCode: 0,
  })
  pending[1].resolve(EMPTY_CLIENT_RESULT)
  await first
  assert.equal(service.status.activeWorkspace.name, "new")
})

test("stopping a pending refresh rejects the late response", async () => {
  let pendingCount = 0
  const runner = {
    run(_argv, options) {
      pendingCount += 1
      return new Promise((resolve) => {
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
  assert.equal(pendingCount, 2)
})
