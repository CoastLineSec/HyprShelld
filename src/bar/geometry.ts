/**
 * The single source of bar geometry.
 *
 * Both the GTK surface and the Fluid Glass target are derived from the values
 * here. Reconstructing either one independently allows the compositor material
 * and the widget to disagree, which is visible as a misaligned or stale glass
 * edge, so every consumer takes its numbers from `barGeometryFor`.
 */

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

/** Content height of the bar itself, excluding any outer margin. */
export const BAR_CONTENT_HEIGHT = 44

/** Outer spacing that makes the floating bar read as a detached surface. */
export const BAR_FLOATING_MARGIN = Object.freeze({
  horizontal: 12,
  vertical: 8,
})

/** Corner radius applied to any corner that is not attached to a screen edge. */
export const BAR_CORNER_RADIUS = 18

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

const FLOATING_MARGINS: BarMargins = Object.freeze({
  top: BAR_FLOATING_MARGIN.vertical,
  right: BAR_FLOATING_MARGIN.horizontal,
  bottom: BAR_FLOATING_MARGIN.vertical,
  left: BAR_FLOATING_MARGIN.horizontal,
})

const FLOATING_CORNERS: BarCorners = Object.freeze({
  topLeft: BAR_CORNER_RADIUS,
  topRight: BAR_CORNER_RADIUS,
  bottomRight: BAR_CORNER_RADIUS,
  bottomLeft: BAR_CORNER_RADIUS,
})

/** Top corners meet the monitor edge and must not be rounded away from it. */
const ATTACHED_CORNERS: BarCorners = Object.freeze({
  topLeft: 0,
  topRight: 0,
  bottomRight: BAR_CORNER_RADIUS,
  bottomLeft: BAR_CORNER_RADIUS,
})

/**
 * Resolves the complete geometry for one monitor.
 *
 * Returns null when the monitor is too narrow to hold a bar, which the caller
 * treats as "publish no surface for this output" rather than as an error.
 */
export function barGeometryFor(
  attachment: BarAttachment,
  monitorWidth: number,
): BarGeometry | null {
  if (!Number.isFinite(monitorWidth) || monitorWidth <= 0) return null

  const margins = attachment === "attached"
    ? ATTACHED_MARGINS
    : FLOATING_MARGINS
  const width = monitorWidth - margins.left - margins.right
  if (width <= 0) return null

  return Object.freeze({
    attachment,
    margins,
    corners: attachment === "attached"
      ? ATTACHED_CORNERS
      : FLOATING_CORNERS,
    rect: Object.freeze({
      x: margins.left,
      y: margins.top,
      width,
      height: BAR_CONTENT_HEIGHT,
    }),
  })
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
