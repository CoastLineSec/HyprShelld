export interface BarWorkspaceView {
  readonly available: boolean
  readonly id: number | null
  readonly name: string
  readonly text: string
}

export interface BarClockView {
  readonly available: boolean
  readonly text: string
}

export interface BarOutputStatus {
  readonly outputId: string
  readonly namespace: string
  readonly targetId: string
  readonly presentation: "neutral" | "glass"
  readonly workspace: BarWorkspaceView
}

export interface BarStatus {
  readonly count: number
  readonly glass: number
  readonly neutral: number
  readonly clock: BarClockView
  readonly outputs: readonly BarOutputStatus[]
}
