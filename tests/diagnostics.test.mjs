import assert from "node:assert/strict"
import test from "node:test"

import {
  DiagnosticService,
  formatDiagnostic,
  sanitizeContext,
} from "../src/diagnostics/DiagnosticService.ts"

test("filters diagnostics below the configured level", () => {
  const records = []
  const diagnostics = new DiagnosticService("warning", (record) => {
    records.push(record)
  })
  diagnostics.debug("debug", "hidden")
  diagnostics.info("info", "hidden")
  diagnostics.warning("warning", "visible")
  diagnostics.error("error", "visible")
  assert.deepEqual(
    records.map(({ code }) => code),
    ["warning", "error"],
  )
})

test("redacts ownership tokens and nested secret fields", () => {
  assert.deepEqual(
    sanitizeContext({
      token: "owner-token",
      sessionId: "session",
      nested: { password: "private", count: 2 },
      values: [{ authorization: "secret" }],
    }),
    {
      token: "[redacted]",
      sessionId: "session",
      nested: { password: "[redacted]", count: 2 },
      values: [{ authorization: "[redacted]" }],
    },
  )
})

test("formats stable structured context", () => {
  assert.equal(
    formatDiagnostic({
      level: "warning",
      code: "config-invalid",
      message: "Using defaults",
      context: { path: "fluidGlass.enabled" },
    }),
    '[hyprshelld] WARNING config-invalid: Using defaults {"path":"fluidGlass.enabled"}',
  )
})

test("survives cyclic and over-deep context instead of overflowing", () => {
  const cyclic = { name: "loop" }
  cyclic.self = cyclic
  assert.deepEqual(sanitizeContext({ cyclic }), {
    cyclic: { name: "loop", self: "[cycle]" },
  })

  let deep = { value: 0 }
  const root = deep
  for (let level = 0; level < 32; level += 1) {
    deep = deep.child = { value: level + 1 }
  }
  const sanitized = JSON.stringify(sanitizeContext({ root }))
  assert.match(sanitized, /"\[depth-limit\]"/)
  assert.doesNotMatch(sanitized, /"value":31/)
})
