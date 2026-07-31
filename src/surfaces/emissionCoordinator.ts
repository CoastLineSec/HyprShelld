export class LatestEmissionCoordinator {
  private active: Promise<void> | null = null
  private requested = false
  private readonly emitOnce: () => Promise<void>

  constructor(emitOnce: () => Promise<void>) {
    this.emitOnce = emitOnce
  }

  request(): Promise<void> {
    this.requested = true
    if (this.active) return this.active

    const active = Promise.resolve().then(() => this.drain())
    this.active = active
    const settled = (): void => {
      if (this.active !== active) return
      this.active = null
      if (this.requested) void this.request()
    }
    void active.then(settled, settled)
    return active
  }

  private async drain(): Promise<void> {
    while (this.requested) {
      this.requested = false
      await this.emitOnce()
    }
  }
}
