import type { DashPanelEdge } from "../dash/types.ts"
import type {
  FluidGlassVisibilityTransition,
} from "../services/fluidglass/types.ts"
import type { BarMonitorGeometry, BarRect } from "./geometry.ts"

export const DASH_PANEL_VISIBILITY_DURATION_MS = 220
export const DASH_PANEL_VISIBILITY_EASING = "ease-out-cubic" as const

/**
 * How long a settled-hidden panel keeps its layer surface before releasing it.
 *
 * Destroying the surface the moment a panel hides forces the next reveal to
 * create one and win a race against the compositor mapping it before the glass
 * transition can anchor to a first successful draw. Under rapid fullscreen
 * toggling that race is usually lost, and the panel snaps in without glass.
 * Holding the surface briefly lets a quick reveal reuse a mapped, resolvable
 * one instead.
 *
 * The cost is that a mapped overlay blocks direct scanout, so the window is
 * kept short and a panel that stays hidden still releases the surface.
 */
export const DASH_PANEL_HIDDEN_RETENTION_MS = 500

/**
 * Whether a hidden panel is still holding its layer surface.
 *
 * `live` is any panel that is not settled hidden; `grace` is settled hidden
 * with the surface retained; `released` is settled hidden with no surface.
 */
export type DashPanelRetentionState = "live" | "grace" | "released"

export type DashPanelVisibilityState =
  | "visible-floating"
  | "visible-attached"
  | "hiding"
  | "hidden-fullscreen"
  | "revealing-floating"
  | "revealing-attached"

export type DashPanelInputState = "active" | "empty" | "absent"

export interface VisibilityFrame {
  readonly offset: Readonly<{ x: number; y: number }>
  readonly opacity: number
  readonly progress: number
  readonly complete: boolean
}

export class LatestVisibilityCoordinator<T> {
  private nextRevision = 0
  private pending: Readonly<{ value: T; revision: number }> | null = null
  private running: Promise<void> | null = null
  private readonly apply: (
    value: T,
    revision: number,
  ) => Promise<void>
  private readonly supersede: (revision: number) => void
  private readonly failed: (error: unknown) => void

  constructor(
    apply: (value: T, revision: number) => Promise<void>,
    supersede: (revision: number) => void = () => {},
    failed: (error: unknown) => void = () => {},
  ) {
    this.apply = apply
    this.supersede = supersede
    this.failed = failed
  }

  request(value: T): number {
    const revision = ++this.nextRevision
    this.pending = Object.freeze({ value, revision })
    this.supersede(revision)
    this.ensureRunning()
    return revision
  }

  cancel(): number {
    const revision = ++this.nextRevision
    this.pending = null
    this.supersede(revision)
    return revision
  }

  async whenIdle(): Promise<void> {
    while (this.running) await this.running
  }

  private ensureRunning(): void {
    if (this.running) return
    const running = this.drain()
    this.running = running
    const finished = (error?: unknown): void => {
      if (this.running !== running) return
      this.running = null
      if (error !== undefined) this.failed(error)
      if (this.pending) this.ensureRunning()
    }
    void running.then(
      () => finished(),
      (error) => finished(error),
    )
  }

  private async drain(): Promise<void> {
    while (this.pending) {
      const request = this.pending
      this.pending = null
      await this.apply(request.value, request.revision)
    }
  }
}

export function outwardTravel(
  edge: DashPanelEdge,
  monitor: BarMonitorGeometry,
  rect: BarRect,
): number {
  switch (edge) {
    case "top":
      return rect.y + rect.height
    case "bottom":
      return monitor.height - rect.y
    case "left":
      return rect.x + rect.width
    case "right":
      return monitor.width - rect.x
  }
}

export function visibilityFrame(
  transition: FluidGlassVisibilityTransition,
  monotonicMs: number,
): VisibilityFrame {
  const elapsed = Math.max(
    0,
    Math.min(
      transition.durationMs,
      monotonicMs - transition.anchorMs,
    ),
  )
  const linear = transition.durationMs === 0
    ? 1
    : elapsed / transition.durationMs
  const eased = 1 - (1 - linear) ** 3
  return Object.freeze({
    offset: Object.freeze({
      x: transition.sourceOffset.x +
        (transition.destinationOffset.x -
          transition.sourceOffset.x) * eased,
      y: transition.sourceOffset.y +
        (transition.destinationOffset.y -
          transition.sourceOffset.y) * eased,
    }),
    opacity: transition.sourceOpacity +
      (transition.destinationOpacity -
        transition.sourceOpacity) * eased,
    progress: linear,
    complete: linear >= 1,
  })
}

export function visibleState(
  attachment: "floating" | "attached",
): DashPanelVisibilityState {
  return attachment === "attached"
    ? "visible-attached"
    : "visible-floating"
}
