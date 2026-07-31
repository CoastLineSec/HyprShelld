import assert from "node:assert/strict"
import test from "node:test"

import {
  attachmentHandoffTargets,
  generationHandoffTargets,
  presentationAppliesToCurrentSurface,
} from "../src/surfaces/presentation.ts"

test("presentation acknowledgement applies only to the current surface lifetime", () => {
  const expected = { targetId: "bar-DP-1", lifetime: 7, revision: 11 }

  assert.equal(
    presentationAppliesToCurrentSurface(expected, {
      targetId: "bar-DP-1",
      lifetime: 7,
      revision: 11,
    }),
    true,
  )
  assert.equal(
    presentationAppliesToCurrentSurface(expected, {
      targetId: "bar-DP-1",
      lifetime: 8,
      revision: 11,
    }),
    false,
  )
  assert.equal(
    presentationAppliesToCurrentSurface(expected, {
      targetId: "bar-HDMI-A-1",
      lifetime: 7,
      revision: 11,
    }),
    false,
  )
  assert.equal(
    presentationAppliesToCurrentSurface(expected, {
      targetId: "bar-DP-1",
      lifetime: 7,
      revision: 12,
    }),
    false,
  )
  assert.equal(presentationAppliesToCurrentSurface(expected, null), false)
})

test("only an already presented attachment transition requests handoff", () => {
  assert.deepEqual(
    attachmentHandoffTargets("bar-DP-1", true, true),
    ["bar-DP-1"],
  )
  assert.deepEqual(
    attachmentHandoffTargets("bar-DP-1", false, true),
    [],
  )
  assert.deepEqual(
    attachmentHandoffTargets("bar-DP-1", true, false),
    [],
  )
})

test("an attachment generation retains every still-desired presented monitor", () => {
  assert.deepEqual(
    generationHandoffTargets(
      ["bar-HDMI-A-1", "bar-DP-2", "bar-DP-1"],
      ["bar-DP-1", "bar-DP-2", "bar-HDMI-A-1"],
    ),
    ["bar-DP-1", "bar-DP-2", "bar-HDMI-A-1"],
  )
})

test("removing one transitioned target retains every unchanged presented monitor", () => {
  assert.deepEqual(
    generationHandoffTargets(
      ["bar-removed", "bar-DP-1", "bar-DP-2"],
      ["bar-DP-1", "bar-DP-2"],
    ),
    ["bar-DP-1", "bar-DP-2"],
  )
})

test("adding a target retains every unchanged presented monitor", () => {
  assert.deepEqual(
    generationHandoffTargets(
      ["bar-DP-1"],
      ["bar-DP-1", "bar-DP-2"],
    ),
    ["bar-DP-1"],
  )
})

test("revealing an unpresented target retains other presented monitors", () => {
  assert.deepEqual(
    generationHandoffTargets(
      ["bar-DP-1", "bar-HDMI-A-1"],
      ["bar-DP-1", "bar-DP-2", "bar-HDMI-A-1"],
    ),
    ["bar-DP-1", "bar-HDMI-A-1"],
  )
})

test("generation handoff retains every still-desired presented target", () => {
  assert.deepEqual(
    generationHandoffTargets(
      ["bar-DP-1", "bar-DP-2", "bar-removed"],
      ["bar-DP-1", "bar-HDMI-A-1"],
    ),
    ["bar-DP-1"],
  )
  assert.deepEqual(
    generationHandoffTargets(
      ["bar-DP-1", "bar-DP-2"],
      ["bar-DP-1", "bar-DP-2"],
    ),
    ["bar-DP-1", "bar-DP-2"],
  )
})
