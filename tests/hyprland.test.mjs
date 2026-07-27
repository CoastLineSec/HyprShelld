import assert from "node:assert/strict"
import test from "node:test"

import { DiagnosticService } from "../src/diagnostics/DiagnosticService.ts"
import { HyprlandClient } from "../src/services/hyprland/HyprlandClient.ts"
import { HyprlandService } from "../src/services/hyprland/HyprlandService.ts"
import { parseActiveWorkspace } from "../src/services/hyprland/protocol.ts"
import { CancellationController } from "../src/services/process/CommandRunner.ts"

function runnerReturning(result) {
  return {
    calls: [],
    async run(argv, options) {
      this.calls.push({ argv, options })
      return result
    },
  }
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

test("reports malformed JSON and unexpected response shapes", () => {
  assert.equal(parseActiveWorkspace("{").code, "invalid-json")
  assert.equal(
    parseActiveWorkspace('{"id":"4","name":"4","monitor":"DP-1"}').code,
    "invalid-response",
  )
})

test("invokes hyprctl as an argument vector without a shell", async () => {
  const runner = runnerReturning({
    ok: true,
    stdout: '{"id":1,"name":"1","monitor":"eDP-1"}',
    stderr: "",
    exitCode: 0,
  })
  const client = new HyprlandClient(runner, 1234)
  const result = await client.activeWorkspace()
  assert.equal(result.ok, true)
  assert.deepEqual(runner.calls[0].argv, ["hyprctl", "-j", "activeworkspace"])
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
    const result = await new HyprlandClient(runner).activeWorkspace()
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

test("a stale probe cannot overwrite a newer start", async () => {
  const pending = []
  const runner = {
    run() {
      return new Promise((resolve) => pending.push(resolve))
    },
  }
  const service = new HyprlandService(
    new HyprlandClient(runner),
    new DiagnosticService("error", () => undefined),
  )
  const first = service.start()
  const second = service.start()
  pending[1]({
    ok: true,
    stdout: JSON.stringify({ id: 2, name: "new", monitor: "DP-2" }),
    stderr: "",
    exitCode: 0,
  })
  await second
  pending[0]({
    ok: true,
    stdout: JSON.stringify({ id: 1, name: "stale", monitor: "DP-1" }),
    stderr: "",
    exitCode: 0,
  })
  await first
  assert.equal(service.status.activeWorkspace.name, "new")
})

test("service availability follows the probe without throwing", async () => {
  const records = []
  const diagnostics = new DiagnosticService("debug", (record) => records.push(record))
  const successful = new HyprlandService(
    new HyprlandClient(
      runnerReturning({
        ok: true,
        stdout: '{"id":2,"name":"dev","monitor":"DP-2"}',
        stderr: "",
        exitCode: 0,
      }),
    ),
    diagnostics,
  )
  await successful.start()
  assert.equal(successful.status.available, true)
  assert.equal(successful.status.activeWorkspace.name, "dev")
  assert.equal(records.at(-1).code, "hyprland-available")

  const failed = new HyprlandService(
    new HyprlandClient(
      runnerReturning({
        ok: false,
        kind: "timeout",
        message: "timed out",
        stdout: "",
        stderr: "",
        exitCode: null,
      }),
    ),
    diagnostics,
  )
  await failed.start()
  assert.equal(failed.status.available, false)
  assert.equal(failed.status.failure.code, "timeout")
})

test("stopping a pending service probe cancels it", async () => {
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
  const service = new HyprlandService(
    new HyprlandClient(runner),
    new DiagnosticService("error", () => undefined),
  )
  const pending = service.start()
  service.stop()
  await pending
  assert.equal(service.status.available, false)
  assert.equal(typeof resolveRun, "function")
})
