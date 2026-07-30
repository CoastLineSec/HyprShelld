import type { BarWorkspaceView } from "./types.ts"

export interface VerticalWorkspacePresentation {
  readonly id: string
  readonly name: string
  readonly accessibleText: string
}

export function verticalWorkspacePresentation(
  workspace: BarWorkspaceView,
): VerticalWorkspacePresentation {
  const numericName = workspace.id === null
    ? ""
    : String(workspace.id)
  const usefulName = workspace.name.trim()

  return Object.freeze({
    id: workspace.id === null ? "—" : numericName,
    name:
      usefulName && usefulName !== numericName
        ? usefulName
        : "",
    accessibleText: workspace.text,
  })
}
