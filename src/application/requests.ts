export interface RequestContext {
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
