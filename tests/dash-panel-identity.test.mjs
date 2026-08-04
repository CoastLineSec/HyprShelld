import assert from "node:assert/strict"
import test from "node:test"

import {
  DEFAULT_DASH_PANEL,
  DEFAULT_DASH_PANEL_COLLECTION,
  PRIMARY_DASH_PANEL_ID,
} from "../src/dash/types.ts"
import {
  createDashPanelInstanceIdentity,
  isDashPanelId,
} from "../src/dash/identity.ts"

test("the default collection owns one mandatory primary Dash Panel", () => {
  assert.deepEqual(DEFAULT_DASH_PANEL_COLLECTION, {
    nextOrdinal: 2,
    panels: [{
      id: "dash1",
      displayName: "Dash Panel",
      enabled: true,
      anchoring: true,
      edge: "top",
      fluidGlassEnabled: true,
      monitorTarget: { mode: "all" },
      floatingGeometry: {
        margins: { top: 8, right: 12, bottom: 8, left: 12 },
        roundness: 18,
      },
    }],
  })
  assert.equal(DEFAULT_DASH_PANEL.id, PRIMARY_DASH_PANEL_ID)
  assert.equal(Object.isFrozen(DEFAULT_DASH_PANEL_COLLECTION), true)
  assert.equal(Object.isFrozen(DEFAULT_DASH_PANEL_COLLECTION.panels), true)
  assert.equal(Object.isFrozen(DEFAULT_DASH_PANEL), true)
  assert.equal(Object.isFrozen(DEFAULT_DASH_PANEL.monitorTarget), true)
  assert.equal(Object.isFrozen(DEFAULT_DASH_PANEL.floatingGeometry), true)
  assert.equal(
    Object.isFrozen(DEFAULT_DASH_PANEL.floatingGeometry.margins),
    true,
  )
})

test("stable panel ids use the permanent dash ordinal format", () => {
  for (const id of ["dash1", "dash2", "dash999"]) {
    assert.equal(isDashPanelId(id), true)
  }
  for (const id of ["dash0", "dash01", "dash", "Dash1", 1, null]) {
    assert.equal(isDashPanelId(id), false)
  }
})

test("runtime identity is the panel and output tuple", () => {
  assert.deepEqual(createDashPanelInstanceIdentity("dash3", "HDMI-A-2"), {
    kind: "dash",
    definitionId: "dash3",
    panelId: "dash3",
    outputId: "HDMI-A-2",
    instanceId: "dash3@HDMI-A-2",
    surfaceId: "dash3-HDMI-A-2",
    namespace: "hyprshelld:dash:dash3:HDMI-A-2",
    targetId: "dash-dash3-HDMI-A-2",
  })
})
