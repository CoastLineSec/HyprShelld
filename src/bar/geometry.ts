/**
 * The single source of bar geometry.
 *
 * Both the GTK surface and the Fluid Glass target are derived from the values
 * here. Reconstructing either one independently allows the compositor material
 * and the widget to disagree, which is visible as a misaligned or stale glass
 * edge, so every consumer takes its numbers from `resolveBarGeometry`.
 */

import type { DashPanelFloatingGeometry } from "../dash/types.ts"

export type BarAttachment = "floating" | "attached"

export interface BarMargins {
  readonly top: number
  readonly right: number
  readonly bottom: number
  readonly left: number
}

export interface BarCorners {
  readonly topLeft: number
  readonly topRight: number
  readonly bottomRight: number
  readonly bottomLeft: number
}

export interface BarRect {
  readonly x: number
  readonly y: number
  readonly width: number
  readonly height: number
}

export interface BarGeometry {
  readonly attachment: BarAttachment
  readonly margins: BarMargins
  readonly corners: BarCorners
  /** Material rectangle, surface-local, in logical pixels. */
  readonly rect: BarRect
}

export type BarGeometryFailure =
  | "invalid-monitor-size"
  | "horizontal-margins-exceed-monitor"
  | "vertical-margins-exceed-monitor"
  | "roundness-exceeds-panel"

export type BarGeometryResolution =
  | Readonly<{
      state: "resolved"
      reason: null
      geometry: BarGeometry
    }>
  | Readonly<{
      state: "unavailable"
      reason: BarGeometryFailure
      geometry: null
    }>

export interface BarMonitorGeometry {
  readonly width: number
  readonly height: number
}

/** Content height of the bar itself, excluding any outer margin. */
export const BAR_CONTENT_HEIGHT = 44

/**
 * Attached state collapses every margin, not only the top and sides.
 *
 * A remaining bottom margin would reserve space the bar does not occupy and
 * leave a gap between the bar and the window beneath it, which is the
 * condition attachment exists to remove.
 */
const ATTACHED_MARGINS: BarMargins = Object.freeze({
  top: 0,
  right: 0,
  bottom: 0,
  left: 0,
})

/** Attached presentation is one straight rectangular strip across the output. */
const ATTACHED_CORNERS: BarCorners = Object.freeze({
  topLeft: 0,
  topRight: 0,
  bottomRight: 0,
  bottomLeft: 0,
})

/**
 * Resolves one endpoint against a monitor's logical geometry.
 *
 * Configuration stores intent. This resolver is the only place that turns
 * that intent into GTK, input-region and Fluid Glass geometry.
 */
export function resolveBarGeometry(
  attachment: BarAttachment,
  monitor: BarMonitorGeometry,
  floating: DashPanelFloatingGeometry,
): BarGeometryResolution {
  if (
    !Number.isFinite(monitor.width) ||
    !Number.isFinite(monitor.height) ||
    monitor.width <= 0 ||
    monitor.height <= 0
  ) {
    return Object.freeze({
      state: "unavailable",
      reason: "invalid-monitor-size",
      geometry: null,
    })
  }

  const margins: BarMargins = attachment === "attached"
    ? ATTACHED_MARGINS
    : floating.margins
  const width = monitor.width - margins.left - margins.right
  if (width <= 0) {
    return Object.freeze({
      state: "unavailable",
      reason: "horizontal-margins-exceed-monitor",
      geometry: null,
    })
  }
  if (margins.top + BAR_CONTENT_HEIGHT + margins.bottom > monitor.height) {
    return Object.freeze({
      state: "unavailable",
      reason: "vertical-margins-exceed-monitor",
      geometry: null,
    })
  }

  const roundness = attachment === "attached" ? 0 : floating.roundness
  if (roundness > Math.min(width, BAR_CONTENT_HEIGHT) / 2) {
    return Object.freeze({
      state: "unavailable",
      reason: "roundness-exceeds-panel",
      geometry: null,
    })
  }
  const corners = attachment === "attached"
    ? ATTACHED_CORNERS
    : Object.freeze({
        topLeft: roundness,
        topRight: roundness,
        bottomRight: roundness,
        bottomLeft: roundness,
      })

  return Object.freeze({
    state: "resolved",
    reason: null,
    geometry: Object.freeze({
      attachment,
      margins: Object.freeze({ ...margins }),
      corners,
      rect: Object.freeze({
        x: margins.left,
        y: margins.top,
        width,
        height: BAR_CONTENT_HEIGHT,
      }),
    }),
  })
}

export function barGeometryFor(
  attachment: BarAttachment,
  monitor: BarMonitorGeometry,
  floating: DashPanelFloatingGeometry,
): BarGeometry | null {
  return resolveBarGeometry(attachment, monitor, floating).geometry
}

/**
 * Total vertical space the surface occupies, which the layer-shell exclusive
 * zone follows. Attached state reserves exactly the bar, so a maximized window
 * begins where the bar ends.
 */
export function barReservedHeight(geometry: BarGeometry): number {
  return geometry.margins.top + geometry.rect.height + geometry.margins.bottom
}

/** Structural equality for suppressing redundant GTK and target updates. */
export function barGeometryEquals(
  left: BarGeometry | null,
  right: BarGeometry | null,
): boolean {
  if (left === right) return true
  if (!left || !right) return false
  return (
    left.attachment === right.attachment &&
    left.margins.top === right.margins.top &&
    left.margins.right === right.margins.right &&
    left.margins.bottom === right.margins.bottom &&
    left.margins.left === right.margins.left &&
    left.corners.topLeft === right.corners.topLeft &&
    left.corners.topRight === right.corners.topRight &&
    left.corners.bottomRight === right.corners.bottomRight &&
    left.corners.bottomLeft === right.corners.bottomLeft &&
    left.rect.x === right.rect.x &&
    left.rect.y === right.rect.y &&
    left.rect.width === right.rect.width &&
    left.rect.height === right.rect.height
  )
}

/** True when every corner shares one radius, which the glass can send as a simple rounded rect. */
export function cornersAreUniform(corners: BarCorners): boolean {
  return (
    corners.topLeft === corners.topRight &&
    corners.topRight === corners.bottomRight &&
    corners.bottomRight === corners.bottomLeft
  )
}
