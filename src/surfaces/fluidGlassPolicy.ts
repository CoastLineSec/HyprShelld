import type { DashPanelDefinition } from "../dash/types.ts"
import type { FluidGlassStatus } from "../services/fluidglass/types.ts"

export type PanelFluidGlassPresentationMode =
  | "glass"
  | "neutral"
  | "waiting-for-drawn"
  | "fallback"

export type PanelFluidGlassPresentationReason =
  | "drawn"
  | "panel-disabled"
  | "global-disabled"
  | "geometry-unavailable"
  | "plugin-unavailable"
  | "plugin-incompatible"
  | "renderer-not-ready"
  | "runtime-degraded"
  | "waiting-for-drawn"

export interface PanelFluidGlassPolicy {
  readonly panelEnabled: boolean
  readonly globalEnabled: boolean
  readonly eligible: boolean
  readonly targetPublished: boolean
  readonly targetId: string | null
  readonly pluginAvailable: boolean
  readonly protocolCompatible: boolean
  readonly rendererReady: boolean
  readonly mode: PanelFluidGlassPresentationMode
  readonly reason: PanelFluidGlassPresentationReason
}

export interface PanelGlassLivenessCandidate {
  readonly targetId: string
  readonly output: string
  readonly eligible: boolean
}

export function resolveReadyGlassTargets(
  candidates: readonly PanelGlassLivenessCandidate[],
  liveness: Readonly<{
    drawingTargets: readonly string[]
    drawingOutputs: readonly string[]
    exactTargets: boolean
  }>,
): ReadonlySet<string> {
  const ready = new Set<string>()
  if (liveness.exactTargets) {
    const drawn = new Set(liveness.drawingTargets)
    for (const candidate of candidates) {
      if (candidate.eligible && drawn.has(candidate.targetId)) {
        ready.add(candidate.targetId)
      }
    }
    return ready
  }

  const eligiblePerOutput = new Map<string, number>()
  for (const candidate of candidates) {
    if (!candidate.eligible) continue
    eligiblePerOutput.set(
      candidate.output,
      (eligiblePerOutput.get(candidate.output) ?? 0) + 1,
    )
  }
  const drawing = new Set(liveness.drawingOutputs)
  for (const candidate of candidates) {
    if (
      candidate.eligible &&
      drawing.has(candidate.output) &&
      eligiblePerOutput.get(candidate.output) === 1
    ) {
      ready.add(candidate.targetId)
    }
  }
  return ready
}

export function panelFluidGlassEligible(
  panel: Pick<DashPanelDefinition, "fluidGlassEnabled">,
  globalEnabled: boolean,
): boolean {
  return globalEnabled && panel.fluidGlassEnabled
}

export function resolvePanelFluidGlassPolicy(options: Readonly<{
  panel: Pick<DashPanelDefinition, "fluidGlassEnabled">
  globalEnabled: boolean
  runtime: FluidGlassStatus
  targetId: string
  geometryAvailable: boolean
  presented: boolean
}>): PanelFluidGlassPolicy {
  const configuredEligible = panelFluidGlassEligible(
    options.panel,
    options.globalEnabled,
  )
  const targetPublished = configuredEligible && options.geometryAvailable
  const common = {
    panelEnabled: options.panel.fluidGlassEnabled,
    globalEnabled: options.globalEnabled,
    eligible: configuredEligible,
    targetPublished,
    targetId: targetPublished ? options.targetId : null,
    pluginAvailable: options.runtime.pluginAvailable,
    protocolCompatible: options.runtime.protocolCompatible,
    rendererReady: options.runtime.rendererReady,
  }

  if (!options.panel.fluidGlassEnabled) {
    return Object.freeze({
      ...common,
      mode: "neutral",
      reason: "panel-disabled",
    })
  }
  if (!options.globalEnabled) {
    return Object.freeze({
      ...common,
      mode: "neutral",
      reason: "global-disabled",
    })
  }
  if (!options.geometryAvailable) {
    return Object.freeze({
      ...common,
      mode: "neutral",
      reason: "geometry-unavailable",
    })
  }
  if (options.presented) {
    return Object.freeze({
      ...common,
      mode: "glass",
      reason: "drawn",
    })
  }
  if (!options.runtime.pluginAvailable || !options.runtime.transportActive) {
    return Object.freeze({
      ...common,
      mode: "fallback",
      reason: "plugin-unavailable",
    })
  }
  if (!options.runtime.protocolCompatible) {
    return Object.freeze({
      ...common,
      mode: "fallback",
      reason: "plugin-incompatible",
    })
  }
  if (!options.runtime.rendererReady) {
    return Object.freeze({
      ...common,
      mode: "fallback",
      reason: "renderer-not-ready",
    })
  }
  if (
    options.runtime.phase === "degraded" ||
    options.runtime.phase === "reconnecting"
  ) {
    return Object.freeze({
      ...common,
      mode: "fallback",
      reason: "runtime-degraded",
    })
  }
  return Object.freeze({
    ...common,
    mode: "waiting-for-drawn",
    reason: "waiting-for-drawn",
  })
}
