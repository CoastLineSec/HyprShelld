export interface RequestContext {
  configuration?: Readonly<{
    path: string | null
    validity: string
  }>
  fluidGlass?: Readonly<{
    configured: boolean
    phase: string
    desiredTargets: number
    drawnTargets: number
    fallbackRequired: boolean
  }>
  hyprland?: Readonly<{
    available: boolean
    activeWorkspace: Readonly<{
      id: number
      name: string
      monitor: string
    }> | null
  }>
  surfaceCount: number
}

export interface RequestResult {
  action: "none" | "quit"
  exitCode: number
  response: string
}

function success(result: Record<string, unknown>): RequestResult {
  return {
    action: "none",
    exitCode: 0,
    response: JSON.stringify({ ok: true, result }),
  }
}

export function routeRequest(
  args: readonly string[],
  context: RequestContext,
): RequestResult {
  const command = args[0] ?? "status"

  switch (command) {
    case "ping":
      return success({ reply: "pong" })
    case "status":
      return success({
        applicationId: "io.github.coastlinesec.hgs",
        configuration: {
          path: context.configuration?.path ?? null,
          validity: context.configuration?.validity ?? "loading",
        },
        fluidGlass: {
          configured: context.fluidGlass?.configured ?? false,
          phase: context.fluidGlass?.phase ?? "closed",
          desiredTargets: context.fluidGlass?.desiredTargets ?? 0,
          drawnTargets: context.fluidGlass?.drawnTargets ?? 0,
          fallbackRequired: context.fluidGlass?.fallbackRequired ?? false,
        },
        hyprland: {
          available: context.hyprland?.available ?? false,
          activeWorkspace: context.hyprland?.activeWorkspace
            ? {
                id: context.hyprland.activeWorkspace.id,
                name: context.hyprland.activeWorkspace.name,
                monitor: context.hyprland.activeWorkspace.monitor,
              }
            : null,
        },
        running: true,
        surfaces: context.surfaceCount,
      })
    case "quit":
      return {
        ...success({ quitting: true }),
        action: "quit",
      }
    default:
      return {
        action: "none",
        exitCode: 2,
        response: JSON.stringify({
          ok: false,
          error: {
            code: "unknown-command",
            message: `Unknown command: ${command}`,
          },
        }),
      }
  }
}
