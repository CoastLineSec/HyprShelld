import assert from "node:assert/strict"
import test from "node:test"

import {
  allocateBarRegions,
  workspaceCharacterLimit,
} from "../src/bar/layout.ts"
import {
  UNAVAILABLE_WORKSPACE,
  workspaceView,
} from "../src/bar/workspaceItem.ts"

function assertNoOverlap(allocation) {
  assert.equal(
    allocation.centerX,
    Math.floor(
      (allocation.totalWidth - allocation.centerWidth) / 2,
    ),
  )
  assert.ok(
    allocation.startWidth <= allocation.centerX,
    "start region overlaps the centered region",
  )
  assert.ok(
    allocation.endX >= allocation.centerX + allocation.centerWidth,
    "end region overlaps the centered region",
  )
}

test("keeps the center exact with balanced side content", () => {
  const allocation = allocateBarRegions(1200, 180, 240, 180)
  assert.deepEqual(allocation, {
    totalWidth: 1200,
    startWidth: 180,
    centerWidth: 240,
    endWidth: 180,
    centerX: 480,
    endX: 1020,
  })
  assertNoOverlap(allocation)
})

test("long left or right content cannot displace or overlap the center", () => {
  const longLeft = allocateBarRegions(1000, 5000, 240, 0)
  const longRight = allocateBarRegions(1000, 0, 240, 5000)
  assert.equal(longLeft.centerX, 380)
  assert.equal(longRight.centerX, 380)
  assert.equal(longLeft.startWidth, 368)
  assert.equal(longRight.endWidth, 368)
  assertNoOverlap(longLeft)
  assertNoOverlap(longRight)
})

test("narrow widths shrink sides and then the center without negative sizes", () => {
  for (const width of [0, 1, 80, 239, 240, 320]) {
    const allocation = allocateBarRegions(width, 1000, 240, 1000)
    assertNoOverlap(allocation)
    for (const field of [
      "totalWidth",
      "startWidth",
      "centerWidth",
      "endWidth",
      "centerX",
      "endX",
    ]) {
      assert.equal(Number.isFinite(allocation[field]), true)
      assert.ok(allocation[field] >= 0)
    }
  }
})

test("empty right region preserves true center across monitor widths", () => {
  for (const width of [320, 640, 1280, 1920, 3440]) {
    const allocation = allocateBarRegions(width, 600, 240, 0)
    assert.equal(allocation.endWidth, 0)
    assertNoOverlap(allocation)
    assert.ok(workspaceCharacterLimit(width) >= 1)
  }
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
