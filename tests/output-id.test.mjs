import assert from "node:assert/strict"
import test from "node:test"

import { normalizeOutputId } from "../src/surfaces/outputId.ts"

test("preserves a normal Wayland connector name", () => {
  assert.equal(normalizeOutputId("DP-4", 0), "DP-4")
})

test("normalizes namespace-unsafe connector characters", () => {
  assert.equal(normalizeOutputId(" Display Port / 4 ", 0), "Display-Port-4")
})

test("uses a non-negative fallback monitor identifier", () => {
  assert.equal(normalizeOutputId(null, -3), "monitor-0")
})
