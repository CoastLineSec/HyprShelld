import type {
  BarGeometryStatus,
  BarOutputStatus,
  BarStatus,
  BarTransitionStatus,
} from "../bar/types.ts"
import type { FluidGlassStatus } from "../services/fluidglass/types.ts"
import type { ComponentHealth } from "../supervision/Component.ts"
import type { ColorsServiceStatus } from "../colors/types.ts"
import type { ThemeServiceStatus } from "../themes/types.ts"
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
  components?: readonly ComponentHealth[]
  colors?: ColorsServiceStatus
  theme?: ThemeServiceStatus
  bars?: BarStatus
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
  drawingOutputs: Object.freeze([]),
  drawingTargets: Object.freeze([]),
  targetLiveness: false,
  rendererReady: false,
  eventConnection: "stopped",
  phase: "closed",
  desiredTargets: 0,
  activeGeneration: null,
  lastSynchronization: "not-started",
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
    drawingOutputs: [...status.drawingOutputs],
    drawingTargets: [...status.drawingTargets],
    targetLiveness: status.targetLiveness,
    rendererReady: status.rendererReady,
    eventConnection: status.eventConnection,
    phase: status.phase,
    desiredTargets: status.desiredTargets,
    activeGeneration: status.activeGeneration,
    lastSynchronization: status.lastSynchronization,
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

function pickColors(
  colors: ColorsServiceStatus | undefined,
): StatusResponse["colors"] {
  if (!colors) return null
  return {
    state: colors.state,
    source: { kind: "builtin", id: colors.source.id },
    palette: colors.snapshot
      ? {
          serviceGeneration: colors.snapshot.serviceGeneration,
          paletteId: colors.snapshot.bundle.paletteId,
          displayName: colors.snapshot.bundle.displayName,
          origin: colors.snapshot.bundle.origin,
          generationFingerprint: colors.snapshot.bundle.generationFingerprint,
          provenance: { ...colors.snapshot.bundle.provenance },
        }
      : null,
    darkValid: colors.darkValid,
    lightValid: colors.lightValid,
    fallbackReason: colors.fallbackReason,
    lastErrorCode: colors.lastErrorCode,
  }
}

function pickTheme(
  theme: ThemeServiceStatus | undefined,
): StatusResponse["theme"] {
  if (!theme) return null
  return {
    state: theme.state,
    configured: {
      enabled: theme.configured.enabled,
      variant: theme.configured.variant,
      shell: {
        colors: theme.configured.shell.colors,
        fluidGlass: theme.configured.shell.fluidGlass,
      },
      applications: {
        ghostty: {
          mode: theme.configured.applications.ghostty.mode,
        },
      },
    },
    presentation: {
      generation: theme.presentation.generation,
      generationFingerprint: theme.presentation.generationFingerprint,
      variant: theme.presentation.variant,
      paletteId: theme.presentation.paletteId,
      fluidGlassEnabled: theme.presentation.fluidGlassEnabled,
      fallbackReason: theme.presentation.fallbackReason,
    },
    targets: theme.targets.map((target) => ({
      id: target.id,
      requestedMode: target.requestedMode,
      effectiveMode: target.effectiveMode,
      state: target.state,
      detected: target.detected,
      generationFingerprint: target.generationFingerprint,
      reload: target.reload,
      fallbackReason: target.fallbackReason,
    })),
    lastErrorCode: theme.lastErrorCode,
  }
}

export function statusResponse(context: RequestContext): StatusResponse {
  return {
    applicationId: "io.github.coastlinesec.hyprshelld",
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
    components: [...(context.components ?? [])].map((component) => ({
      id: component.id,
      kind: component.kind,
      state: component.state,
      restarts: component.restarts,
      lastExitStatus: component.lastExitStatus,
      lastFailureCode: component.lastFailureCode,
      desiredConfigurationGeneration:
        component.desiredConfigurationGeneration,
      appliedConfigurationGeneration:
        component.appliedConfigurationGeneration,
      protocolVersion: component.protocolVersion,
      nextRestartDelayMs: component.nextRestartDelayMs,
    })),
    colors: pickColors(context.colors),
    theme: pickTheme(context.theme),
    bars: pickBars(context.bars),
  }
}
