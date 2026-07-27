const DEFAULT_CENTER_WIDTH = 240
const DEFAULT_REGION_GAP = 12
const APPROXIMATE_CHARACTER_WIDTH = 8

export interface BarRegionAllocation {
  readonly totalWidth: number
  readonly startWidth: number
  readonly centerWidth: number
  readonly endWidth: number
  readonly centerX: number
  readonly endX: number
}

function finiteLength(value: number): number {
  return Number.isFinite(value) ? Math.max(0, Math.floor(value)) : 0
}

export function allocateBarRegions(
  totalWidth: number,
  startNaturalWidth: number,
  centerNaturalWidth: number,
  endNaturalWidth: number,
  gap = DEFAULT_REGION_GAP,
): BarRegionAllocation {
  const width = finiteLength(totalWidth)
  const requestedCenter = finiteLength(centerNaturalWidth)
  const regionGap = finiteLength(gap)
  const centerWidth = Math.min(width, requestedCenter)
  const sideCapacity = Math.max(
    0,
    Math.floor((width - centerWidth - regionGap * 2) / 2),
  )
  const startWidth = Math.min(
    finiteLength(startNaturalWidth),
    sideCapacity,
  )
  const endWidth = Math.min(finiteLength(endNaturalWidth), sideCapacity)

  return Object.freeze({
    totalWidth: width,
    startWidth,
    centerWidth,
    endWidth,
    centerX: Math.floor((width - centerWidth) / 2),
    endX: width - endWidth,
  })
}

export function workspaceCharacterLimit(totalWidth: number): number {
  const allocation = allocateBarRegions(
    totalWidth,
    totalWidth,
    DEFAULT_CENTER_WIDTH,
    0,
  )
  return Math.max(
    1,
    Math.floor(allocation.startWidth / APPROXIMATE_CHARACTER_WIDTH),
  )
}
