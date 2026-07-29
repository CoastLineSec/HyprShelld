import type {
  DashPanelId,
  DashPanelInstanceIdentity,
} from "./types.ts"

const PANEL_ID = /^dash[1-9][0-9]*$/
const OUTPUT_ID = /^[A-Za-z0-9._-]+$/

export function isDashPanelId(value: unknown): value is DashPanelId {
  return typeof value === "string" && PANEL_ID.test(value)
}

export function createDashPanelInstanceIdentity(
  panelId: DashPanelId,
  outputId: string,
): DashPanelInstanceIdentity {
  if (!isDashPanelId(panelId)) {
    throw new Error(`Invalid Dash Panel id: ${panelId}`)
  }
  if (!outputId || !OUTPUT_ID.test(outputId)) {
    throw new Error(`Invalid Dash Panel output id: ${outputId}`)
  }

  return Object.freeze({
    panelId,
    outputId,
    instanceId: `${panelId}@${outputId}`,
    surfaceId: `${panelId}-${outputId}`,
    namespace: `hgs:dash:${panelId}:${outputId}`,
    targetId: `dash-${panelId}-${outputId}`,
  })
}
