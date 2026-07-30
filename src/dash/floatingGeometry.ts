import type { DashPanelFloatingGeometry } from "./types.ts"

export function floatingGeometriesEqual(
  left: DashPanelFloatingGeometry,
  right: DashPanelFloatingGeometry,
): boolean {
  return (
    left.roundness === right.roundness &&
    left.margins.top === right.margins.top &&
    left.margins.right === right.margins.right &&
    left.margins.bottom === right.margins.bottom &&
    left.margins.left === right.margins.left
  )
}
