import type { BarStatus } from "../bar/types.ts"
import type { SurfaceProcessHealth } from "../surfaces/protocol.ts"

export interface RequestContext {
  configuration?: Readonly<{
    path: string | null
    validity: string
  }>
  fluidGlass?: Readonly<{
    configured: boolean
    transportActive: boolean
    pluginAvailable: boolean
    protocolCompatible: boolean
    presentationHandoffSupported: boolean
    presentationMorphSupported: boolean
    presentationOutputLocalMorphSupported: boolean
    visibilityTransitionSupported: boolean
    rendererReady: boolean
    eventConnection: string
    phase: string
    desiredTargets: number
    resolvedTargets: number
    drawnTargets: number
    retainedTargets: number
    inactiveTargets: number
    neutralTargets: number
    activeGeneration: number | null
    fallbackRequired: boolean
    lastSynchronization: string
    maximumReadinessSequence: number
    compositorInstance: string | null
    lastError: Readonly<{ code: string }> | null
  }>
  hyprland?: Readonly<{
    available: boolean
    activeWorkspace: Readonly<{
      id: number
      name: string
      monitor: string
    }> | null
    workspaces: readonly Readonly<{
      id: number
      name: string
      monitor: string
      focused: boolean
    }>[]
    attachments: readonly Readonly<{
      monitor: string
      activeWorkspaceId: number
      attachment: "floating" | "attached"
      workspaceState: "normal" | "maximized" | "fullscreen"
      reason:
        | "active-workspace-maximized"
        | "active-workspace-fullscreen"
        | "active-workspace-not-maximized"
    }>[]
  }>
  surfaceProcess?: SurfaceProcessHealth
  bars?: BarStatus
}

export interface RequestResult {
  action: "none" | "quit" | "reload" | "launch-settings"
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
          transportActive: context.fluidGlass?.transportActive ?? false,
          pluginAvailable: context.fluidGlass?.pluginAvailable ?? false,
          protocolCompatible: context.fluidGlass?.protocolCompatible ?? false,
          presentationHandoffSupported:
            context.fluidGlass?.presentationHandoffSupported ?? false,
          presentationMorphSupported:
            context.fluidGlass?.presentationMorphSupported ?? false,
          presentationOutputLocalMorphSupported:
            context.fluidGlass
              ?.presentationOutputLocalMorphSupported ?? false,
          visibilityTransitionSupported:
            context.fluidGlass?.visibilityTransitionSupported ?? false,
          rendererReady: context.fluidGlass?.rendererReady ?? false,
          eventConnection: context.fluidGlass?.eventConnection ?? "stopped",
          phase: context.fluidGlass?.phase ?? "closed",
          desiredTargets: context.fluidGlass?.desiredTargets ?? 0,
          resolvedTargets: context.fluidGlass?.resolvedTargets ?? 0,
          drawnTargets: context.fluidGlass?.drawnTargets ?? 0,
          retainedTargets: context.fluidGlass?.retainedTargets ?? 0,
          inactiveTargets: context.fluidGlass?.inactiveTargets ?? 0,
          neutralTargets: context.fluidGlass?.neutralTargets ?? 0,
          activeGeneration: context.fluidGlass?.activeGeneration ?? null,
          fallbackRequired: context.fluidGlass?.fallbackRequired ?? false,
          lastSynchronization:
            context.fluidGlass?.lastSynchronization ?? "not-started",
          maximumReadinessSequence:
            context.fluidGlass?.maximumReadinessSequence ?? 0,
          compositorInstance:
            context.fluidGlass?.compositorInstance ?? null,
          lastErrorCode: context.fluidGlass?.lastError?.code ?? null,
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
          workspaces: (context.hyprland?.workspaces ?? []).map(
            ({ id, name, monitor, focused }) => ({
              id,
              name,
              monitor,
              focused,
            }),
          ),
          attachments: (context.hyprland?.attachments ?? []).map(
            ({
              monitor,
              activeWorkspaceId,
              attachment,
              workspaceState,
              reason,
            }) => ({
              monitor,
              activeWorkspaceId,
              attachment,
              workspaceState,
              reason,
            }),
          ),
        },
        running: true,
        surfaceProcess: {
          state: context.surfaceProcess?.state ?? "stopped",
          restarts: context.surfaceProcess?.restarts ?? 0,
          lastExitStatus: context.surfaceProcess?.lastExitStatus ?? null,
        },
        bars: {
          count: context.bars?.count ?? 0,
          glass: context.bars?.glass ?? 0,
          neutral: context.bars?.neutral ?? context.bars?.count ?? 0,
          hidden: context.bars?.hidden ?? 0,
          panels: (context.bars?.panels ?? []).map(
            ({
              id,
              displayName,
              enabled,
              fluidGlassEnabled,
              globalFluidGlassEnabled,
              fluidGlassEligible,
              edge,
              orientation,
              monitorTarget,
              floatingGeometry,
              runtimeInstanceIds,
            }) => ({
              id,
              displayName,
              enabled,
              fluidGlassEnabled,
              globalFluidGlassEnabled,
              fluidGlassEligible,
              edge,
              orientation,
              monitorTarget: {
                mode: monitorTarget.mode,
                configuredConnectors: [
                  ...monitorTarget.configuredConnectors,
                ],
                resolvedConnectors: [
                  ...monitorTarget.resolvedConnectors,
                ],
                unresolvedConnectors: [
                  ...monitorTarget.unresolvedConnectors,
                ],
              },
              floatingGeometry: {
                margins: { ...floatingGeometry.margins },
                roundness: floatingGeometry.roundness,
              },
              runtimeInstanceIds: [...runtimeInstanceIds],
            }),
          ),
          clock: {
            available: context.bars?.clock.available ?? false,
            text: context.bars?.clock.text ?? "Time unavailable",
          },
          outputs: (context.bars?.outputs ?? []).map((output) => ({
            panelId: output.panelId,
            displayName: output.displayName,
            instanceId: output.instanceId,
            monitor: output.monitor,
            outputId: output.outputId,
            connector: output.connector,
            namespace: output.namespace,
            targetId: output.targetId,
            presentation: output.presentation,
            fluidGlass: output.fluidGlass,
            workspace: {
              available: output.workspace.available,
              id: output.workspace.id,
              name: output.workspace.name,
              text: output.workspace.text,
            },
            attachment: output.attachment,
            attachmentReason: output.attachmentReason,
            edge: output.edge,
            orientation: output.orientation,
            recreation: output.recreation,
            transition: output.transition,
            workspaceState: output.workspaceState,
            visibility: output.visibility,
            resolvedFloatingGeometry: output.resolvedFloatingGeometry,
            attachedGeometry: output.attachedGeometry,
            geometry: output.geometry,
          })),
        },
      })
    case "reload":
      // Re-reads the configuration file and applies the diagnostic level,
      // Fluid Glass configuration and the primary Dash Panel definition.
      // Presentation changes re-prove exact target drawing without changing
      // the stable panel or runtime-instance identity.
      return {
        ...success({ reloading: true }),
        action: "reload",
      }
    case "quit":
      return {
        ...success({ quitting: true }),
        action: "quit",
      }
    case "settings":
      // Opens HGS Settings, which runs as its own independent application. A
      // second invocation focuses the existing window rather than starting a
      // second one.
      return {
        ...success({ opening: "settings" }),
        action: "launch-settings",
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
