import type {
  BarGeometryStatus,
  BarOutputStatus,
  BarStatus,
  BarTransitionStatus,
} from "../bar/types.ts"
import type { FluidGlassStatus } from "../services/fluidglass/types.ts"
import type { SurfaceProcessHealth } from "../surfaces/protocol.ts"
import type {
  StatusHyprland,
  StatusResponse,
} from "./status.ts"

export interface RequestContext {
  configuration?: Readonly<{
    path: string | null
    validity: string
  }>
  fluidGlass?: FluidGlassStatus
  hyprland?: StatusHyprland
  surfaceProcess?: SurfaceProcessHealth
  bars?: BarStatus
}

export interface RequestResult {
  action: "none" | "quit" | "reload" | "launch-settings"
  exitCode: number
  response: string
}

function success(result: object): RequestResult {
  return {
    action: "none",
    exitCode: 0,
    response: JSON.stringify({ ok: true, result }),
  }
}

// Every branch of the response is picked field by field, never spread or
// passed through whole. That is the mechanism behind the documented
// guarantee: a value the shell holds internally — a session token, a raw
// plugin response — cannot reach the wire unless a line here names it.

const EMPTY_FLUID_GLASS: FluidGlassStatus = Object.freeze({
  configured: false,
  transportActive: false,
  pluginAvailable: false,
  protocolCompatible: false,
  presentationHandoffSupported: false,
  visibilityTransitionSupported: false,
  outputLivenessSupported: false,
  drawingOutputs: Object.freeze([]),
  rendererReady: false,
  eventConnection: "stopped",
  phase: "closed",
  desiredTargets: 0,
  resolvedTargets: 0,
  drawnTargets: 0,
  retainedTargets: 0,
  inactiveTargets: 0,
  neutralTargets: 0,
  activeGeneration: null,
  fallbackRequired: false,
  lastSynchronization: "not-started",
  maximumReadinessSequence: 0,
  compositorInstance: null,
  lastError: null,
})

function pickFluidGlass(
  status: FluidGlassStatus,
): StatusResponse["fluidGlass"] {
  return {
    configured: status.configured,
    transportActive: status.transportActive,
    pluginAvailable: status.pluginAvailable,
    protocolCompatible: status.protocolCompatible,
    presentationHandoffSupported: status.presentationHandoffSupported,
    visibilityTransitionSupported: status.visibilityTransitionSupported,
    outputLivenessSupported: status.outputLivenessSupported,
    drawingOutputs: [...status.drawingOutputs],
    rendererReady: status.rendererReady,
    eventConnection: status.eventConnection,
    phase: status.phase,
    desiredTargets: status.desiredTargets,
    resolvedTargets: status.resolvedTargets,
    drawnTargets: status.drawnTargets,
    retainedTargets: status.retainedTargets,
    inactiveTargets: status.inactiveTargets,
    neutralTargets: status.neutralTargets,
    activeGeneration: status.activeGeneration,
    fallbackRequired: status.fallbackRequired,
    lastSynchronization: status.lastSynchronization,
    maximumReadinessSequence: status.maximumReadinessSequence,
    compositorInstance: status.compositorInstance,
    lastErrorCode: status.lastError?.code ?? null,
  }
}

function pickGeometry(
  geometry: BarGeometryStatus | null,
): BarGeometryStatus | null {
  if (!geometry) return null
  return {
    edge: geometry.edge,
    orientation: geometry.orientation,
    anchors: [...geometry.anchors],
    margins: { ...geometry.margins },
    thickness: geometry.thickness,
    primarySpan: geometry.primarySpan,
    visibleSpan: geometry.visibleSpan,
    reservedExtent: geometry.reservedExtent,
    envelopeExtent: geometry.envelopeExtent,
    monitorRect: { ...geometry.monitorRect },
    surfaceRect: { ...geometry.surfaceRect },
    cornerRadii: { ...geometry.cornerRadii },
    fluidGlassShape: geometry.fluidGlassShape,
  }
}

function pickTransition(
  transition: BarTransitionStatus,
): BarTransitionStatus {
  return {
    state: transition.state,
    current: transition.current
      ? { rect: { ...transition.current.rect }, radius: transition.current.radius }
      : null,
    destination: transition.destination
      ? {
          rect: { ...transition.destination.rect },
          radius: transition.destination.radius,
        }
      : null,
    envelopeExtent: transition.envelopeExtent,
    exclusiveZone: transition.exclusiveZone,
    reducedMotion: transition.reducedMotion,
  }
}

function pickOutput(output: BarOutputStatus): BarOutputStatus {
  return {
    panelId: output.panelId,
    displayName: output.displayName,
    instanceId: output.instanceId,
    outputId: output.outputId,
    connector: output.connector,
    namespace: output.namespace,
    targetId: output.targetId,
    presentation: output.presentation,
    fluidGlass: {
      panelEnabled: output.fluidGlass.panelEnabled,
      globalEnabled: output.fluidGlass.globalEnabled,
      eligible: output.fluidGlass.eligible,
      targetPublished: output.fluidGlass.targetPublished,
      targetId: output.fluidGlass.targetId,
      pluginAvailable: output.fluidGlass.pluginAvailable,
      protocolCompatible: output.fluidGlass.protocolCompatible,
      rendererReady: output.fluidGlass.rendererReady,
      mode: output.fluidGlass.mode,
      reason: output.fluidGlass.reason,
    },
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
    transition: pickTransition(output.transition),
    workspaceState: output.workspaceState,
    visibility: {
      state: output.visibility.state,
      mapped: output.visibility.mapped,
      input: output.visibility.input,
      exclusiveZone: output.visibility.exclusiveZone,
      transitionId: output.visibility.transitionId,
      direction: output.visibility.direction,
      durationMs: output.visibility.durationMs,
      destination: output.visibility.destination,
      fallbackReason: output.visibility.fallbackReason,
      transitionState: output.visibility.transitionState,
      retention: output.visibility.retention,
    },
    resolvedFloatingGeometry: {
      state: output.resolvedFloatingGeometry.state,
      reason: output.resolvedFloatingGeometry.reason,
      geometry: pickGeometry(output.resolvedFloatingGeometry.geometry),
    },
    attachedGeometry: pickGeometry(output.attachedGeometry),
    geometry: pickGeometry(output.geometry),
  }
}

function pickBars(bars: BarStatus | undefined): BarStatus {
  return {
    count: bars?.count ?? 0,
    glass: bars?.glass ?? 0,
    neutral: bars?.neutral ?? 0,
    hidden: bars?.hidden ?? 0,
    panels: (bars?.panels ?? []).map((panel) => ({
      id: panel.id,
      displayName: panel.displayName,
      enabled: panel.enabled,
      fluidGlassEnabled: panel.fluidGlassEnabled,
      globalFluidGlassEnabled: panel.globalFluidGlassEnabled,
      fluidGlassEligible: panel.fluidGlassEligible,
      edge: panel.edge,
      orientation: panel.orientation,
      monitorTarget: {
        mode: panel.monitorTarget.mode,
        configuredConnectors: [...panel.monitorTarget.configuredConnectors],
        resolvedConnectors: [...panel.monitorTarget.resolvedConnectors],
        unresolvedConnectors: [...panel.monitorTarget.unresolvedConnectors],
      },
      floatingGeometry: {
        margins: { ...panel.floatingGeometry.margins },
        roundness: panel.floatingGeometry.roundness,
      },
      runtimeInstanceIds: [...panel.runtimeInstanceIds],
    })),
    clock: {
      available: bars?.clock.available ?? false,
      text: bars?.clock.text ?? "Time unavailable",
      vertical: {
        weekday: bars?.clock.vertical.weekday ?? "",
        month: bars?.clock.vertical.month ?? "",
        day: bars?.clock.vertical.day ?? "",
        time: bars?.clock.vertical.time ?? "",
        dayPeriod: bars?.clock.vertical.dayPeriod ?? "",
      },
    },
    outputs: (bars?.outputs ?? []).map(pickOutput),
  }
}

function statusResponse(context: RequestContext): StatusResponse {
  return {
    applicationId: "io.github.coastlinesec.hgs",
    configuration: {
      path: context.configuration?.path ?? null,
      validity: context.configuration?.validity ?? "loading",
    },
    fluidGlass: pickFluidGlass(context.fluidGlass ?? EMPTY_FLUID_GLASS),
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
        ({ id, name, monitor, focused }) => ({ id, name, monitor, focused }),
      ),
      attachments: (context.hyprland?.attachments ?? []).map(
        ({ monitor, activeWorkspaceId, attachment, workspaceState, reason }) => ({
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
    bars: pickBars(context.bars),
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
      return success(statusResponse(context))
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
