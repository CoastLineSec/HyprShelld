/**
 * How long a settled-hidden panel keeps its layer surface before releasing it.
 *
 * Hiding is a compositor-animated margin move, so the surface is still mapped
 * just off the output when the slide completes. Holding it briefly lets a
 * quick reveal be a pure margin restore — no new surface, no re-mapping, no
 * republish. The cost is that a mapped overlay blocks direct scanout, so the
 * window is kept short and a panel that stays hidden still releases the
 * surface and retires its glass target.
 */
export const DASH_PANEL_HIDDEN_RETENTION_MS = 500

/**
 * Whether a hidden panel is still holding its layer surface.
 *
 * `live` is any panel that is not settled hidden; `grace` is hidden with the
 * surface retained just off the output; `released` is hidden with no surface.
 */
export type DashPanelRetentionState = "live" | "grace" | "released"

export type DashPanelVisibilityState =
  | "visible"
  | "hidden-grace"
  | "hidden"

export type DashPanelInputState = "active" | "empty" | "absent"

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
