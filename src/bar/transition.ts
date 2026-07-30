import type {
  FluidGlassPresentationMorph,
  FluidGlassPresentationMorphEndpoint,
} from "../services/fluidglass/types.ts"

export const BAR_ATTACHMENT_MORPH_DURATION_MS = 240
export const BAR_ATTACHMENT_MORPH_EASING = "ease-out-cubic" as const

export interface BarTransitionFrame {
  readonly rect: FluidGlassPresentationMorphEndpoint["rect"]
  readonly radius: number
  readonly progress: number
  readonly complete: boolean
}

function easeOutCubic(progress: number): number {
  const remaining = 1 - Math.max(0, Math.min(1, progress))
  return 1 - remaining * remaining * remaining
}

function interpolate(source: number, destination: number, progress: number): number {
  return Math.round(source + (destination - source) * progress)
}

export function barTransitionFrame(
  morph: FluidGlassPresentationMorph,
  monotonicMs: number,
): BarTransitionFrame {
  const elapsed = Math.max(0, monotonicMs - morph.anchorMs)
  const progress = Math.min(1, elapsed / morph.durationMs)
  const eased = easeOutCubic(progress)
  return Object.freeze({
    rect: Object.freeze({
      x: interpolate(morph.source.rect.x, morph.destination.rect.x, eased),
      y: interpolate(morph.source.rect.y, morph.destination.rect.y, eased),
      width: interpolate(
        morph.source.rect.width,
        morph.destination.rect.width,
        eased,
      ),
      height: interpolate(
        morph.source.rect.height,
        morph.destination.rect.height,
        eased,
      ),
    }),
    radius: interpolate(morph.source.radius, morph.destination.radius, eased),
    progress,
    complete: progress >= 1,
  })
}

export function morphMatchesDestination(
  morph: FluidGlassPresentationMorph,
  destination: FluidGlassPresentationMorphEndpoint,
): boolean {
  return (
    morph.destination.radius === destination.radius &&
    morph.destination.rect.x === destination.rect.x &&
    morph.destination.rect.y === destination.rect.y &&
    morph.destination.rect.width === destination.rect.width &&
    morph.destination.rect.height === destination.rect.height
  )
}
