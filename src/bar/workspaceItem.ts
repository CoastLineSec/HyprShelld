import type { ActiveWorkspace } from "../services/hyprland/types.ts"
import type { BarWorkspaceView } from "./types.ts"

export const UNAVAILABLE_WORKSPACE: BarWorkspaceView = Object.freeze({
  available: false,
  id: null,
  name: "",
  text: "Workspace unavailable",
})

export function workspaceView(
  workspace: ActiveWorkspace | null,
): BarWorkspaceView {
  if (!workspace) return UNAVAILABLE_WORKSPACE

  const name = workspace.name.trim()
  const numericName = String(workspace.id)
  return Object.freeze({
    available: true,
    id: workspace.id,
    name,
    text:
      name && name !== numericName
        ? `Workspace ${workspace.id} · ${name}`
        : `Workspace ${workspace.id}`,
  })
}
