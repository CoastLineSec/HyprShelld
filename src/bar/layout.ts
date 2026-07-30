const DEFAULT_CENTER_WIDTH = 240
const DEFAULT_REGION_GAP = 12
const APPROXIMATE_CHARACTER_WIDTH = 8

export interface PanelRegionAllocation {
  readonly totalSpan: number
  readonly startWidth: number
  readonly centerWidth: number
  readonly endWidth: number
  readonly centerOffset: number
  readonly endOffset: number
}

function finiteLength(value: number): number {
  return Number.isFinite(value) ? Math.max(0, Math.floor(value)) : 0
}

export function allocatePanelRegions(
  totalSpan: number,
  startNaturalWidth: number,
  centerNaturalWidth: number,
  endNaturalWidth: number,
  gap = DEFAULT_REGION_GAP,
): PanelRegionAllocation {
  const span = finiteLength(totalSpan)
  const requestedCenter = finiteLength(centerNaturalWidth)
  const regionGap = finiteLength(gap)
  const centerWidth = Math.min(span, requestedCenter)
  const sideCapacity = Math.max(
    0,
    Math.floor((span - centerWidth - regionGap * 2) / 2),
  )
  const startWidth = Math.min(
    finiteLength(startNaturalWidth),
    sideCapacity,
  )
  const endWidth = Math.min(finiteLength(endNaturalWidth), sideCapacity)

  return Object.freeze({
    totalSpan: span,
    startWidth,
    centerWidth,
    endWidth,
    centerOffset: Math.floor((span - centerWidth) / 2),
    endOffset: span - endWidth,
  })
}

export function workspaceCharacterLimit(totalSpan: number): number {
  const allocation = allocatePanelRegions(
    totalSpan,
    totalSpan,
    DEFAULT_CENTER_WIDTH,
    0,
  )
  return Math.max(
    1,
    Math.floor(allocation.startWidth / APPROXIMATE_CHARACTER_WIDTH),
  )
}
