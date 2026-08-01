/**
 * The single source of Dash Panel geometry.
 *
 * Configuration stores physical four-side intent. This module resolves it
 * into edge-local, monitor-local and layer-surface-local geometry consumed by
 * GTK, input regions, exclusive zones and Fluid Glass.
 */

import type {
  DashPanelEdge,
  DashPanelFloatingGeometry,
} from "../dash/types.ts"

export type BarAttachment = "floating" | "attached"
export type PanelOrientation = "horizontal" | "vertical"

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

export interface EdgeAxisMargins {
  readonly start: number
  readonly end: number
  readonly outer: number
  readonly inward: number
}

export interface EdgeLocalRect {
  readonly primary: number
  readonly cross: number
  readonly span: number
  readonly thickness: number
}

export interface BarMonitorGeometry {
  readonly width: number
  readonly height: number
}

export interface BarGeometry {
  readonly attachment: BarAttachment
  readonly edge: DashPanelEdge
  readonly orientation: PanelOrientation
  readonly anchors: readonly DashPanelEdge[]
  readonly margins: BarMargins
  readonly axisMargins: EdgeAxisMargins
  readonly thickness: number
  readonly primarySpan: number
  readonly reservedExtent: number
  readonly envelopeExtent: number
  readonly edgeRect: EdgeLocalRect
  /** Visible rectangle in monitor-local logical coordinates. */
  readonly monitorRect: BarRect
  /** Visible rectangle in the settled layer surface's logical coordinates. */
  readonly surfaceRect: BarRect
  readonly corners: BarCorners
}

/** Where a surface narrower than its edge sits along it. */
export type SurfaceSpanAlignment = "start" | "center" | "end"

/**
 * How far a surface reaches along its edge.
 *
 * The Dash Panel fills the edge. A Dock is only as wide as its contents and
 * sits centred, so its span comes from what it is showing rather than from the
 * monitor. An attached surface always fills regardless of policy — squaring off
 * and spanning the edge is what attachment means.
 */
export type SurfaceSpanPolicy =
  | Readonly<{ kind: "fill" }>
  | Readonly<{
      kind: "content"
      extent: number
      alignment: SurfaceSpanAlignment
    }>

export interface SurfaceMetrics {
  readonly thickness: number
  readonly span: SurfaceSpanPolicy
}

export const FILL_SPAN: SurfaceSpanPolicy = Object.freeze({ kind: "fill" })

export type BarGeometryFailure =
  | "invalid-monitor-size"
  | "primary-margins-exceed-monitor"
  | "cross-margins-exceed-monitor"
  | "roundness-exceeds-panel"
  | "empty-content-span"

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

/** Visible thickness on the cross axis for every supported edge. */
export const DASH_PANEL_THICKNESS = 44

/** The Dash Panel's own metrics, and the default for callers that omit them. */
export const DASH_PANEL_METRICS: SurfaceMetrics = Object.freeze({
  thickness: DASH_PANEL_THICKNESS,
  span: FILL_SPAN,
})

const ZERO_MARGINS: BarMargins = Object.freeze({
  top: 0,
  right: 0,
  bottom: 0,
  left: 0,
})

const SQUARE_CORNERS: BarCorners = Object.freeze({
  topLeft: 0,
  topRight: 0,
  bottomRight: 0,
  bottomLeft: 0,
})

export function panelOrientation(
  edge: DashPanelEdge,
): PanelOrientation {
  return edge === "top" || edge === "bottom"
    ? "horizontal"
    : "vertical"
}

export function panelAnchors(
  edge: DashPanelEdge,
): readonly DashPanelEdge[] {
  switch (edge) {
    case "top":
      return Object.freeze(["top", "left", "right"])
    case "bottom":
      return Object.freeze(["bottom", "left", "right"])
    case "left":
      return Object.freeze(["left", "top", "bottom"])
    case "right":
      return Object.freeze(["right", "top", "bottom"])
  }
}

export function edgeAxisMargins(
  edge: DashPanelEdge,
  margins: BarMargins,
): EdgeAxisMargins {
  switch (edge) {
    case "top":
      return Object.freeze({
        start: margins.left,
        end: margins.right,
        outer: margins.top,
        inward: margins.bottom,
      })
    case "bottom":
      return Object.freeze({
        start: margins.left,
        end: margins.right,
        outer: margins.bottom,
        inward: margins.top,
      })
    case "left":
      return Object.freeze({
        start: margins.top,
        end: margins.bottom,
        outer: margins.left,
        inward: margins.right,
      })
    case "right":
      return Object.freeze({
        start: margins.top,
        end: margins.bottom,
        outer: margins.right,
        inward: margins.left,
      })
  }
}

function primarySpanFor(
  edge: DashPanelEdge,
  monitor: BarMonitorGeometry,
): number {
  return panelOrientation(edge) === "horizontal"
    ? monitor.width
    : monitor.height
}

function crossSpanFor(
  edge: DashPanelEdge,
  monitor: BarMonitorGeometry,
): number {
  return panelOrientation(edge) === "horizontal"
    ? monitor.height
    : monitor.width
}

export function edgeRectToMonitorRect(
  edge: DashPanelEdge,
  monitor: BarMonitorGeometry,
  rect: EdgeLocalRect,
): BarRect {
  switch (edge) {
    case "top":
      return Object.freeze({
        x: rect.primary,
        y: rect.cross,
        width: rect.span,
        height: rect.thickness,
      })
    case "bottom":
      return Object.freeze({
        x: rect.primary,
        y: monitor.height - rect.cross - rect.thickness,
        width: rect.span,
        height: rect.thickness,
      })
    case "left":
      return Object.freeze({
        x: rect.cross,
        y: rect.primary,
        width: rect.thickness,
        height: rect.span,
      })
    case "right":
      return Object.freeze({
        x: monitor.width - rect.cross - rect.thickness,
        y: rect.primary,
        width: rect.thickness,
        height: rect.span,
      })
  }
}

export function edgeRectToSurfaceRect(
  edge: DashPanelEdge,
  envelopeExtent: number,
  rect: EdgeLocalRect,
): BarRect {
  switch (edge) {
    case "top":
      return Object.freeze({
        x: rect.primary,
        y: rect.cross,
        width: rect.span,
        height: rect.thickness,
      })
    case "bottom":
      return Object.freeze({
        x: rect.primary,
        y: envelopeExtent - rect.cross - rect.thickness,
        width: rect.span,
        height: rect.thickness,
      })
    case "left":
      return Object.freeze({
        x: rect.cross,
        y: rect.primary,
        width: rect.thickness,
        height: rect.span,
      })
    case "right":
      return Object.freeze({
        x: envelopeExtent - rect.cross - rect.thickness,
        y: rect.primary,
        width: rect.thickness,
        height: rect.span,
      })
  }
}

export function monitorRectToSurfaceRect(
  edge: DashPanelEdge,
  monitor: BarMonitorGeometry,
  envelopeExtent: number,
  rect: BarRect,
): BarRect {
  switch (edge) {
    case "top":
    case "left":
      return Object.freeze({ ...rect })
    case "bottom":
      return Object.freeze({
        ...rect,
        y: rect.y - (monitor.height - envelopeExtent),
      })
    case "right":
      return Object.freeze({
        ...rect,
        x: rect.x - (monitor.width - envelopeExtent),
      })
  }
}

export function surfaceRectFor(
  geometry: BarGeometry,
  envelopeExtent = geometry.envelopeExtent,
): BarRect {
  return edgeRectToSurfaceRect(
    geometry.edge,
    envelopeExtent,
    geometry.edgeRect,
  )
}

export function resolveBarGeometry(
  attachment: BarAttachment,
  edge: DashPanelEdge,
  monitor: BarMonitorGeometry,
  floating: DashPanelFloatingGeometry,
  metrics: SurfaceMetrics = DASH_PANEL_METRICS,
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
    ? ZERO_MARGINS
    : floating.margins
  const axisMargins = edgeAxisMargins(edge, margins)
  const monitorPrimarySpan = primarySpanFor(edge, monitor)
  const monitorCrossSpan = crossSpanFor(edge, monitor)
  const availableSpan =
    monitorPrimarySpan - axisMargins.start - axisMargins.end
  if (availableSpan <= 0) {
    return Object.freeze({
      state: "unavailable",
      reason: "primary-margins-exceed-monitor",
      geometry: null,
    })
  }

  // An attached surface always fills its edge. That is what attachment is, and
  // it is why a content-sized Dock still squares off and spans the monitor on a
  // maximized workspace exactly as the Dash Panel does.
  const spanPolicy = attachment === "attached" ? FILL_SPAN : metrics.span
  let visibleSpan = availableSpan
  let primaryOffset = axisMargins.start
  if (spanPolicy.kind === "content") {
    const requested = Math.floor(spanPolicy.extent)
    if (!Number.isFinite(requested) || requested <= 0) {
      // A surface with nothing to show has no geometry. The caller treats this
      // the same as any other unavailable instance and draws nothing.
      return Object.freeze({
        state: "unavailable",
        reason: "empty-content-span",
        geometry: null,
      })
    }
    visibleSpan = Math.min(requested, availableSpan)
    const slack = availableSpan - visibleSpan
    primaryOffset =
      axisMargins.start +
      (spanPolicy.alignment === "center"
        ? Math.round(slack / 2)
        : spanPolicy.alignment === "end"
          ? slack
          : 0)
  }

  const reservedExtent =
    axisMargins.outer + metrics.thickness + axisMargins.inward
  if (reservedExtent > monitorCrossSpan) {
    return Object.freeze({
      state: "unavailable",
      reason: "cross-margins-exceed-monitor",
      geometry: null,
    })
  }

  const roundness = attachment === "attached" ? 0 : floating.roundness
  if (
    roundness >
      Math.min(visibleSpan, metrics.thickness) / 2
  ) {
    return Object.freeze({
      state: "unavailable",
      reason: "roundness-exceeds-panel",
      geometry: null,
    })
  }
  const corners = attachment === "attached"
    ? SQUARE_CORNERS
    : Object.freeze({
        topLeft: roundness,
        topRight: roundness,
        bottomRight: roundness,
        bottomLeft: roundness,
      })
  const edgeRect: EdgeLocalRect = Object.freeze({
    primary: primaryOffset,
    cross: axisMargins.outer,
    span: visibleSpan,
    thickness: metrics.thickness,
  })
  const monitorRect = edgeRectToMonitorRect(edge, monitor, edgeRect)
  const surfaceRect = edgeRectToSurfaceRect(
    edge,
    reservedExtent,
    edgeRect,
  )

  return Object.freeze({
    state: "resolved",
    reason: null,
    geometry: Object.freeze({
      attachment,
      edge,
      orientation: panelOrientation(edge),
      anchors: panelAnchors(edge),
      margins: Object.freeze({ ...margins }),
      axisMargins,
      thickness: metrics.thickness,
      primarySpan: monitorPrimarySpan,
      reservedExtent,
      envelopeExtent: reservedExtent,
      edgeRect,
      monitorRect,
      surfaceRect,
      corners,
    }),
  })
}

export function barGeometryFor(
  attachment: BarAttachment,
  edge: DashPanelEdge,
  monitor: BarMonitorGeometry,
  floating: DashPanelFloatingGeometry,
  metrics: SurfaceMetrics = DASH_PANEL_METRICS,
): BarGeometry | null {
  return resolveBarGeometry(attachment, edge, monitor, floating, metrics)
    .geometry
}

export function barReservedExtent(geometry: BarGeometry): number {
  return geometry.reservedExtent
}

export function barGeometryEquals(
  left: BarGeometry | null,
  right: BarGeometry | null,
): boolean {
  if (left === right) return true
  if (!left || !right) return false
  return JSON.stringify(left) === JSON.stringify(right)
}

export function barRectEquals(
  left: BarRect | null,
  right: BarRect | null,
): boolean {
  if (left === right) return true
  if (!left || !right) return false
  return (
    left.x === right.x &&
    left.y === right.y &&
    left.width === right.width &&
    left.height === right.height
  )
}

export function cornersAreUniform(corners: BarCorners): boolean {
  return (
    corners.topLeft === corners.topRight &&
    corners.topRight === corners.bottomRight &&
    corners.bottomRight === corners.bottomLeft
  )
}
