import {
  createShellSurfaceInstanceIdentity,
  isShellSurfaceId,
} from "../surfaces/surfaceIdentity.ts"
import type {
  DashPanelId,
  DashPanelInstanceIdentity,
} from "./types.ts"

// The Dash Panel's view of shell surface identity. The naming rules live in
// surfaceIdentity.ts because every shell surface shares them; this fixes the
// kind and keeps the panel's own vocabulary.

export function isDashPanelId(value: unknown): value is DashPanelId {
  return isShellSurfaceId("dash", value)
}

export function createDashPanelInstanceIdentity(
  panelId: DashPanelId,
  outputId: string,
): DashPanelInstanceIdentity {
  if (!isDashPanelId(panelId)) {
    throw new Error(`Invalid Dash Panel id: ${panelId}`)
  }
  return Object.freeze({
    ...createShellSurfaceInstanceIdentity("dash", panelId, outputId),
    panelId,
  })
}
