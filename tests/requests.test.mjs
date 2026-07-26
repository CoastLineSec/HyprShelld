import assert from "node:assert/strict"
import test from "node:test"

import { routeRequest } from "../src/application/requests.ts"

test("defaults to a status response", () => {
  const response = routeRequest([], { surfaceCount: 3 })
  assert.equal(response.exitCode, 0)
  assert.deepEqual(JSON.parse(response.response), {
    ok: true,
    result: {
      applicationId: "io.github.coastlinesec.hgs",
      running: true,
      surfaces: 3,
    },
  })
})

test("answers health probes", () => {
  const response = routeRequest(["ping"], { surfaceCount: 0 })
  assert.deepEqual(JSON.parse(response.response), {
    ok: true,
    result: { reply: "pong" },
  })
})

test("requests an orderly shutdown", () => {
  const response = routeRequest(["quit"], { surfaceCount: 1 })
  assert.equal(response.action, "quit")
  assert.equal(response.exitCode, 0)
})

test("rejects unknown commands", () => {
  const response = routeRequest(["launch"], { surfaceCount: 1 })
  assert.equal(response.action, "none")
  assert.equal(response.exitCode, 2)
  assert.equal(JSON.parse(response.response).error.code, "unknown-command")
})
