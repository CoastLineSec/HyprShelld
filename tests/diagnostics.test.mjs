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
    '[hgs] WARNING config-invalid: Using defaults {"path":"fluidGlass.enabled"}',
  )
})
