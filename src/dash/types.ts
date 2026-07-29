export const PRIMARY_DASH_PANEL_ID = "dash1" as const
export const DEFAULT_DASH_PANEL_NAME = "Dash Panel"

export type DashPanelId = `dash${number}`

export type DashPanelMonitorTarget =
  | Readonly<{ mode: "all" }>
  | Readonly<{
      mode: "selected"
      connectors: readonly string[]
    }>

export interface DashPanelDefinition {
  readonly id: DashPanelId
  readonly displayName: string
  readonly enabled: boolean
  readonly monitorTarget: DashPanelMonitorTarget
}

export interface DashPanelCollection {
  readonly nextOrdinal: number
  readonly panels: readonly DashPanelDefinition[]
}

export interface DashPanelInstanceIdentity {
  readonly panelId: DashPanelId
  readonly outputId: string
  readonly instanceId: string
  readonly surfaceId: string
  readonly namespace: string
  readonly targetId: string
}

export const DEFAULT_DASH_PANEL_MONITOR_TARGET: DashPanelMonitorTarget =
  Object.freeze({ mode: "all" })

export const DEFAULT_DASH_PANEL: DashPanelDefinition = Object.freeze({
  id: PRIMARY_DASH_PANEL_ID,
  displayName: DEFAULT_DASH_PANEL_NAME,
  enabled: true,
  monitorTarget: DEFAULT_DASH_PANEL_MONITOR_TARGET,
})

export const DEFAULT_DASH_PANEL_COLLECTION: DashPanelCollection =
  Object.freeze({
    nextOrdinal: 2,
    panels: Object.freeze([DEFAULT_DASH_PANEL]),
  })
