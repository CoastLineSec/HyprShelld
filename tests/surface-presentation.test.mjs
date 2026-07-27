import assert from "node:assert/strict"
import test from "node:test"

import {
  presentationAppliesToCurrentSurface,
} from "../src/surfaces/presentation.ts"

test("presentation acknowledgement applies only to the current surface lifetime", () => {
  const expected = { targetId: "foundation-DP-1", lifetime: 7, revision: 11 }

  assert.equal(
    presentationAppliesToCurrentSurface(expected, {
      targetId: "foundation-DP-1",
      lifetime: 7,
      revision: 11,
    }),
    true,
  )
  assert.equal(
    presentationAppliesToCurrentSurface(expected, {
      targetId: "foundation-DP-1",
      lifetime: 8,
      revision: 11,
    }),
    false,
  )
  assert.equal(
    presentationAppliesToCurrentSurface(expected, {
      targetId: "foundation-HDMI-A-1",
      lifetime: 7,
      revision: 11,
    }),
    false,
  )
  assert.equal(
    presentationAppliesToCurrentSurface(expected, {
      targetId: "foundation-DP-1",
      lifetime: 7,
      revision: 12,
    }),
    false,
  )
  assert.equal(presentationAppliesToCurrentSurface(expected, null), false)
})
