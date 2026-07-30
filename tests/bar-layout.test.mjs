import assert from "node:assert/strict"
import test from "node:test"

import {
  allocatePanelRegions,
  workspaceCharacterLimit,
} from "../src/bar/layout.ts"
import {
  UNAVAILABLE_WORKSPACE,
  workspaceView,
} from "../src/bar/workspaceItem.ts"
import {
  verticalWorkspacePresentation,
} from "../src/bar/verticalItems.ts"

function assertNoOverlap(allocation) {
  assert.equal(
    allocation.centerOffset,
    Math.floor(
      (allocation.totalSpan - allocation.centerWidth) / 2,
    ),
  )
  assert.ok(
    allocation.startWidth <= allocation.centerOffset,
    "start region overlaps the centered region",
  )
  assert.ok(
    allocation.endOffset >=
      allocation.centerOffset + allocation.centerWidth,
    "end region overlaps the centered region",
  )
}

test("keeps the center exact with balanced side content", () => {
  const allocation = allocatePanelRegions(1200, 180, 240, 180)
  assert.deepEqual(allocation, {
    totalSpan: 1200,
    startWidth: 180,
    centerWidth: 240,
    endWidth: 180,
    centerOffset: 480,
    endOffset: 1020,
  })
  assertNoOverlap(allocation)
})

test("long left or right content cannot displace or overlap the center", () => {
  const longLeft = allocatePanelRegions(1000, 5000, 240, 0)
  const longRight = allocatePanelRegions(1000, 0, 240, 5000)
  assert.equal(longLeft.centerOffset, 380)
  assert.equal(longRight.centerOffset, 380)
  assert.equal(longLeft.startWidth, 368)
  assert.equal(longRight.endWidth, 368)
  assertNoOverlap(longLeft)
  assertNoOverlap(longRight)
})

test("narrow widths shrink sides and then the center without negative sizes", () => {
  for (const width of [0, 1, 80, 239, 240, 320]) {
    const allocation = allocatePanelRegions(width, 1000, 240, 1000)
    assertNoOverlap(allocation)
    for (const field of [
      "totalSpan",
      "startWidth",
      "centerWidth",
      "endWidth",
      "centerOffset",
      "endOffset",
    ]) {
      assert.equal(Number.isFinite(allocation[field]), true)
      assert.ok(allocation[field] >= 0)
    }
  }
})

test("empty right region preserves true center across monitor widths", () => {
  for (const width of [320, 640, 1280, 1920, 3440]) {
    const allocation = allocatePanelRegions(width, 600, 240, 0)
    assert.equal(allocation.endWidth, 0)
    assertNoOverlap(allocation)
    assert.ok(workspaceCharacterLimit(width) >= 1)
  }
})

test("the same allocation preserves geometric centering on vertical spans", () => {
  const allocation = allocatePanelRegions(1440, 360, 240, 80)
  assert.equal(allocation.centerOffset, 600)
  assertNoOverlap(allocation)
})

test("workspace text includes useful names and has a restrained unavailable form", () => {
  assert.equal(
    workspaceView({ id: 4, name: "4", monitor: "DP-1" }).text,
    "Workspace 4",
  )
  assert.equal(
    workspaceView({ id: 7, name: "docs", monitor: "DP-1" }).text,
    "Workspace 7 · docs",
  )
  assert.equal(workspaceView(null), UNAVAILABLE_WORKSPACE)
})

test("vertical workspace presentation separates identity from bounded display", () => {
  assert.deepEqual(
    verticalWorkspacePresentation(
      workspaceView({ id: 5, name: "HyprGlassShell", monitor: "DP-1" }),
    ),
    {
      id: "5",
      name: "HyprGlassShell",
      accessibleText: "Workspace 5 · HyprGlassShell",
    },
  )
  assert.deepEqual(
    verticalWorkspacePresentation(
      workspaceView({ id: 3, name: "3", monitor: "DP-1" }),
    ),
    {
      id: "3",
      name: "",
      accessibleText: "Workspace 3",
    },
  )
  assert.deepEqual(
    verticalWorkspacePresentation(UNAVAILABLE_WORKSPACE),
    {
      id: "—",
      name: "",
      accessibleText: "Workspace unavailable",
    },
  )
})
