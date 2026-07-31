import Gdk from "gi://Gdk?version=4.0"
import Gio from "gi://Gio?version=2.0"
import GLib from "gi://GLib?version=2.0"
import Gtk from "gi://Gtk?version=4.0"

import { BarSurface, type BarSurfaceHandle } from "../bar/BarSurface.tsx"
import {
  barGeometryEquals,
  barReservedExtent,
  panelOrientation,
  resolveBarGeometry,
  surfaceRectFor,
  type BarAttachment,
  type BarGeometry,
  type BarGeometryResolution,
} from "../bar/geometry.ts"
import {
  BAR_ATTACHMENT_MORPH_DURATION_MS,
  BAR_ATTACHMENT_MORPH_EASING,
} from "../bar/transition.ts"
import {
  DASH_PANEL_HIDDEN_RETENTION_MS,
  DASH_PANEL_VISIBILITY_DURATION_MS,
  DASH_PANEL_VISIBILITY_EASING,
  LatestVisibilityCoordinator,
  outwardTravel,
  visibleState,
  type DashPanelInputState,
  type DashPanelRetentionState,
  type DashPanelVisibilityState,
} from "../bar/visibility.ts"
import type {
  BarClockView,
  BarStatus,
  BarWorkspaceView,
} from "../bar/types.ts"
import { UNAVAILABLE_WORKSPACE, workspaceView } from "../bar/workspaceItem.ts"
import { UNAVAILABLE_CLOCK } from "../services/time/ClockService.ts"
import type { DashPanelDefinition } from "../dash/types.ts"
import { floatingGeometriesEqual } from "../dash/floatingGeometry.ts"
import {
  monitorTargetsEqual,
  resolveMonitorTarget,
  type MonitorTargetResolution,
} from "../dash/monitorTarget.ts"
import type {
  FluidGlassLayerTarget,
  FluidGlassPresentationMorph,
  FluidGlassStatus,
  FluidGlassVisibilityTransition,
} from "../services/fluidglass/types.ts"
import type { HyprlandStatus } from "../services/hyprland/types.ts"
import type { MonitorAttachmentReason } from "../services/hyprland/monitorAttachment.ts"
import type {
  MonitorWorkspaceState,
} from "../services/hyprland/monitorAttachment.ts"
import { reconcileMonitorOwnership } from "./monitorOwnership.ts"
import { normalizeOutputId } from "./outputId.ts"
import {
  attachmentHandoffTargets,
  generationHandoffTargets,
  presentationAppliesToCurrentSurface,
} from "./presentation.ts"
import {
  barGlassTarget,
  createDashPanelTargetIdentity,
  type DashPanelTargetIdentity,
} from "./targetIdentity.ts"
import {
  panelFluidGlassEligible,
  resolvePanelFluidGlassPolicy,
} from "./fluidGlassPolicy.ts"
import { LatestEmissionCoordinator } from "./emissionCoordinator.ts"

interface SurfaceEntry {
  identity: DashPanelTargetIdentity
  panel: DashPanelDefinition
  monitor: Gdk.Monitor
  outputId: string
  connector: string
  surface: BarSurfaceHandle | null
  floatingResolution: BarGeometryResolution
  attachedResolution: BarGeometryResolution
  geometry: BarGeometry | null
  attachment: BarAttachment
  attachmentReason: MonitorAttachmentReason
  workspace: BarWorkspaceView
  glassReady: boolean
  lifetime: number
  geometrySignal: number
  recreation: "settled" | "retiring" | "creating"
  workspaceState: MonitorWorkspaceState
  visibilityState: DashPanelVisibilityState
  visibilityRevision: number
  visibilityTransition: FluidGlassVisibilityTransition | null
  visibilityInput: DashPanelInputState
  visibilityDestination: "floating" | "attached" | "hidden" | null
  visibilityFallbackReason: string | null
  visibilityRetention: DashPanelRetentionState
  hiddenRetentionSource: number
  visibilityCoordinator:
    LatestVisibilityCoordinator<MonitorWorkspaceState> | null
}

export type SurfaceTargetListener = (
  update: SurfaceTargetUpdate,
) =>
  | SurfaceTargetUpdateResult
  | Promise<SurfaceTargetUpdateResult>

export interface SurfaceTargetUpdate {
  readonly targets: readonly FluidGlassLayerTarget[]
  readonly handoffTargetIds: readonly string[]
  readonly morphs: readonly SurfaceMorphRequest[]
  readonly visibilityTransitions:
    readonly SurfaceVisibilityRequest[]
}

export interface SurfaceMorphRequest {
  readonly targetId: string
  readonly transitionId: string
  readonly durationMs: number
  readonly easing: typeof BAR_ATTACHMENT_MORPH_EASING
  readonly coordinateSpace?: "surface-local" | "output-local"
  readonly source?: FluidGlassPresentationMorph["source"]
  readonly destination?: FluidGlassPresentationMorph["destination"]
}

export interface SurfaceVisibilityRequest {
  readonly targetId: string
  readonly transitionId: string
  readonly direction: "hide" | "reveal"
  readonly edge: DashPanelDefinition["edge"]
  readonly sourceRect: Readonly<{
    x: number
    y: number
    width: number
    height: number
  }>
  readonly sourceRadius: number
  readonly travel: number
  readonly durationMs: number
  readonly easing: typeof DASH_PANEL_VISIBILITY_EASING
  readonly output: string
  readonly namespace: string
}

export interface SurfaceTargetUpdateResult {
  readonly acceptedHandoffTargetIds: readonly string[]
  readonly acceptedMorphs?: readonly FluidGlassPresentationMorph[]
  readonly acceptedVisibilityTransitions?:
    readonly FluidGlassVisibilityTransition[]
}

interface PendingHandoffTransition {
  readonly entry: SurfaceEntry
  readonly lifetime: number
  readonly geometry: BarGeometry
  readonly morph: SurfaceMorphRequest | null
  readonly prepareAfterAcceptance: boolean
}

interface PendingVisibilityTransition {
  readonly entry: SurfaceEntry
  readonly lifetime: number
  readonly revision: number
  readonly request: SurfaceVisibilityRequest
  readonly destinationGeometry: BarGeometry
}

export class SurfaceManager {
  private readonly entries = new Map<string, SurfaceEntry>()
  private readonly monitors: Gio.ListModel<Gdk.Monitor>
  private readonly monitorConnectorSignals = new Map<Gdk.Monitor, number>()
  private readonly targetListeners = new Set<SurfaceTargetListener>()
  private readonly pendingHandoffTransitions =
    new Map<string, PendingHandoffTransition>()
  private readonly pendingVisibilityTransitions =
    new Map<string, PendingVisibilityTransition>()
  private monitorSignal = 0
  private nextLifetime = 0
  private nextTransition = 0
  private latestPresentationRevision = 0
  private running = false
  private removalInProgress = false
  private readonly retiredSurfaces = new Set<SurfaceEntry>()
  private clock: BarClockView = UNAVAILABLE_CLOCK
  private workspaceAvailable = false
  private targetResolution: MonitorTargetResolution<Gdk.Monitor>
  private workspaces = new Map<string, HyprlandStatus["workspaces"][number]>()
  private attachments = new Map<
    string,
    HyprlandStatus["attachments"][number]
  >()
  private globalFluidGlassEnabled = false
  private readonly targetEmission: LatestEmissionCoordinator

  constructor(
    private readonly application: Gtk.Application,
    display: Gdk.Display,
    private panelDefinition: DashPanelDefinition,
    private readonly fluidGlassStatus: () => FluidGlassStatus,
  ) {
    this.monitors = display.get_monitors() as Gio.ListModel<Gdk.Monitor>
    this.targetResolution = resolveMonitorTarget(
      panelDefinition.monitorTarget,
      [],
    )
    this.targetEmission = new LatestEmissionCoordinator(
      () => this.emitTargetsOnce(),
    )
  }

  get size(): number {
    return this.entries.size
  }

  get status(): BarStatus {
    const outputs = [...this.entries.values()]
      .sort((left, right) => left.outputId.localeCompare(right.outputId))
      .map((entry) => {
        const target = entry.geometry
          ? barGlassTarget(entry.identity, entry.geometry)
          : null
        const floating = this.serializeGeometryResolution(
          entry.identity,
          entry.floatingResolution,
        )
        const attached = this.serializeGeometry(
          entry.identity,
          entry.attachedResolution.geometry,
        )
        const fluidGlass = resolvePanelFluidGlassPolicy({
          panel: entry.panel,
          globalEnabled: this.globalFluidGlassEnabled,
          runtime: this.fluidGlassStatus(),
          targetId: entry.identity.targetId,
          geometryAvailable: entry.geometry !== null,
          presented: entry.glassReady,
        })
        return Object.freeze({
          panelId: entry.panel.id,
          displayName: entry.panel.displayName,
          instanceId: entry.identity.instanceId,
          monitor: entry.connector,
          outputId: entry.outputId,
          connector: entry.connector,
          namespace: entry.identity.namespace,
          targetId: entry.identity.targetId,
          // A panel settled hidden is hidden whether or not its surface is
          // still held by the grace period; nothing of it is on screen.
          presentation:
            entry.surface === null ||
              entry.visibilityState === "hidden-fullscreen"
              ? "hidden" as const
              : entry.glassReady
                ? "glass" as const
                : "neutral" as const,
          fluidGlass,
          workspace: entry.workspace,
          attachment: entry.attachment,
          attachmentReason: entry.attachmentReason,
          edge: entry.panel.edge,
          orientation: panelOrientation(entry.panel.edge),
          recreation: entry.recreation,
          transition: entry.surface?.transitionStatus() ?? Object.freeze({
            state: "settled" as const,
            transitionId: null,
            coordinateSpace: null,
            source: null,
            current: null,
            destination: null,
            durationMs: null,
            envelopeExtent: 0,
            exclusiveZone: 0,
            reducedMotion: false,
          }),
          workspaceState: entry.workspaceState,
          visibility: Object.freeze({
            state: entry.visibilityState,
            mapped: entry.surface !== null,
            input: entry.visibilityInput,
            exclusiveZone:
              entry.surface?.transitionStatus().exclusiveZone ?? 0,
            transitionId:
              entry.visibilityTransition?.transitionId ?? null,
            direction:
              entry.visibilityTransition?.direction ?? null,
            durationMs:
              entry.visibilityTransition?.durationMs ?? null,
            destination: entry.visibilityDestination,
            fallbackReason: entry.visibilityFallbackReason,
            transitionState: entry.visibilityTransition?.state ?? "none",
            retention: entry.visibilityRetention,
          }),
          resolvedFloatingGeometry: floating,
          attachedGeometry: attached,
          geometry: entry.geometry && target
            ? this.serializeGeometry(entry.identity, entry.geometry)
            : null,
        })
      })
    const glass = outputs.filter(
      ({ presentation }) => presentation === "glass",
    ).length
    const neutral = outputs.filter(
      ({ presentation }) => presentation === "neutral",
    ).length
    const hidden = outputs.filter(
      ({ presentation }) => presentation === "hidden",
    ).length
    const runtimeInstanceIds = Object.freeze(
      outputs.map(({ instanceId }) => instanceId),
    )
    return Object.freeze({
      count: outputs.length,
      glass,
      neutral,
      hidden,
      panels: Object.freeze([
        Object.freeze({
          id: this.panelDefinition.id,
          displayName: this.panelDefinition.displayName,
          enabled: this.panelDefinition.enabled,
          fluidGlassEnabled: this.panelDefinition.fluidGlassEnabled,
          globalFluidGlassEnabled: this.globalFluidGlassEnabled,
          fluidGlassEligible: panelFluidGlassEligible(
            this.panelDefinition,
            this.globalFluidGlassEnabled,
          ),
          edge: this.panelDefinition.edge,
          orientation: panelOrientation(this.panelDefinition.edge),
          monitorTarget: Object.freeze({
            mode: this.panelDefinition.monitorTarget.mode,
            configuredConnectors:
              this.targetResolution.configuredConnectors,
            resolvedConnectors: this.targetResolution.resolvedConnectors,
            unresolvedConnectors:
              this.targetResolution.unresolvedConnectors,
          }),
          floatingGeometry: this.panelDefinition.floatingGeometry,
          runtimeInstanceIds,
        }),
      ]),
      clock: this.clock,
      outputs: Object.freeze(outputs),
    })
  }

  get glassTargets(): readonly FluidGlassLayerTarget[] {
    return Object.freeze(
      [...this.entries.values()].flatMap((entry) => {
        return (
            entry.recreation === "settled" &&
            entry.surface !== null &&
            entry.visibilityState !== "hidden-fullscreen" &&
            entry.geometry &&
            this.entryFluidGlassEligible(entry)
          )
          ? [barGlassTarget(entry.identity, entry.geometry)]
          : []
      }),
    )
  }

  subscribeTargets(listener: SurfaceTargetListener): () => void {
    this.targetListeners.add(listener)
    void Promise.resolve(listener(Object.freeze({
      targets: this.glassTargets,
      handoffTargetIds: Object.freeze([]),
      morphs: Object.freeze([]),
      visibilityTransitions: Object.freeze([]),
    }))).catch(() => {})
    return () => this.targetListeners.delete(listener)
  }

  start(): void {
    if (this.monitorSignal !== 0) return
    this.running = true
    this.monitorSignal = this.monitors.connect("items-changed", () => {
      this.reconcile()
    })
    this.reconcile()
  }

  stop(): void {
    this.running = false
    if (this.monitorSignal !== 0) {
      this.monitors.disconnect(this.monitorSignal)
      this.monitorSignal = 0
    }
    for (const [monitor, signal] of this.monitorConnectorSignals) {
      monitor.disconnect(signal)
    }
    this.monitorConnectorSignals.clear()

    for (const entry of this.entries.values()) {
      entry.visibilityCoordinator?.cancel()
      entry.glassReady = false
      this.releaseHiddenSurface(entry)
      if (entry.geometrySignal !== 0) {
        entry.monitor.disconnect(entry.geometrySignal)
      }
    }
    this.entries.clear()
    this.pendingHandoffTransitions.clear()
    this.pendingVisibilityTransitions.clear()
    this.attachments.clear()
    this.workspaces.clear()
    this.workspaceAvailable = false
    for (const entry of this.retiredSurfaces) {
      this.releaseHiddenSurface(entry)
    }
    this.retiredSurfaces.clear()
    void this.emitTargets()
  }

  setWorkspaceStatus(status: HyprlandStatus): void {
    this.workspaceAvailable = status.available
    this.workspaces = new Map(
      status.workspaces.map((workspace) => [workspace.monitor, workspace]),
    )
    this.attachments = new Map(
      status.attachments.map((attachment) => [
        attachment.monitor,
        attachment,
      ]),
    )
    let geometryChanged = false
    for (const entry of this.entries.values()) {
      const next = this.workspaceForConnector(entry.connector)
      entry.workspace = next
      entry.surface?.setWorkspace(next)
      const attachment = this.attachments.get(entry.connector)
      const workspaceState = attachment?.workspaceState ?? "normal"
      entry.attachmentReason = attachment?.reason ??
        "active-workspace-not-maximized"
      if (workspaceState !== entry.workspaceState) {
        entry.workspaceState = workspaceState
        entry.visibilityCoordinator?.request(workspaceState)
      } else if (workspaceState !== "fullscreen") {
        geometryChanged = this.setMonitorAttachment(
          entry.connector,
          attachment?.attachment ?? "floating",
        ) || geometryChanged
      }
    }
    if (geometryChanged) void this.emitTargets()
  }

  setClockStatus(status: BarClockView): void {
    this.clock = Object.freeze({ ...status })
    for (const entry of this.entries.values()) {
      entry.surface?.setClock(this.clock)
    }
  }

  async setPanelDefinition(
    definition: DashPanelDefinition,
    globalFluidGlassEnabled = this.globalFluidGlassEnabled,
  ): Promise<void> {
    if (definition.id !== this.panelDefinition.id) {
      throw new Error("The primary Dash Panel identity cannot change")
    }
    const targetChanged = !monitorTargetsEqual(
      definition.monitorTarget,
      this.panelDefinition.monitorTarget,
    )
    const enabledChanged =
      definition.enabled !== this.panelDefinition.enabled
    const floatingGeometryChanged = !floatingGeometriesEqual(
      definition.floatingGeometry,
      this.panelDefinition.floatingGeometry,
    )
    const edgeChanged = definition.edge !== this.panelDefinition.edge
    const previousFluidGlassEligible = panelFluidGlassEligible(
      this.panelDefinition,
      this.globalFluidGlassEnabled,
    )
    const nextFluidGlassEligible = panelFluidGlassEligible(
      definition,
      globalFluidGlassEnabled,
    )
    const fluidGlassPolicyChanged =
      definition.fluidGlassEnabled !==
        this.panelDefinition.fluidGlassEnabled ||
      globalFluidGlassEnabled !== this.globalFluidGlassEnabled
    if (
      definition.displayName === this.panelDefinition.displayName &&
      !enabledChanged &&
      !targetChanged &&
      !floatingGeometryChanged &&
      !edgeChanged &&
      !fluidGlassPolicyChanged
    ) {
      return
    }

    this.panelDefinition = Object.freeze({ ...definition })
    this.globalFluidGlassEnabled = globalFluidGlassEnabled
    if (previousFluidGlassEligible && !nextFluidGlassEligible) {
      this.cancelGlassPresentation()
    }
    if (edgeChanged && this.running && definition.enabled) {
      await this.recreateSurfacesForEdge()
    }
    if (this.running && (enabledChanged || targetChanged)) this.reconcile()
    let emitImmediately = false
    for (const entry of this.entries.values()) {
      entry.panel = this.panelDefinition
      if (!floatingGeometryChanged || edgeChanged) continue
      const resolutions = this.geometryResolutionsForMonitor(entry.monitor)
      entry.floatingResolution = resolutions.floating
      entry.attachedResolution = resolutions.attached
      if (entry.attachment !== "floating") continue
      const result = this.transitionEntryToGeometry(
        entry,
        resolutions.floating.geometry,
      )
      emitImmediately = result === "immediate" || emitImmediately
    }
    if (
      this.running &&
      (
        emitImmediately ||
        previousFluidGlassEligible !== nextFluidGlassEligible
      )
    ) {
      await this.emitTargets()
    }
  }

  setTargetGlassReady(
    targetId: string,
    ready: boolean,
    revision: number,
  ): void {
    if (revision < this.latestPresentationRevision) return
    this.latestPresentationRevision = revision
    const entry = [...this.entries.values()].find(
      ({ identity }) => identity.targetId === targetId,
    )
    if (!entry) return
    const expected = { targetId, lifetime: entry.lifetime, revision }
    const sourceId = GLib.idle_add(GLib.PRIORITY_DEFAULT_IDLE, () => {
      const current = [...this.entries.values()].find(
        ({ identity }) => identity.targetId === targetId,
      )
      if (
        current === entry &&
        this.entryFluidGlassEligible(current) &&
        presentationAppliesToCurrentSurface(expected, current
          ? {
              targetId: current.identity.targetId,
              lifetime: current.lifetime,
              revision: this.latestPresentationRevision,
            }
          : null)
      ) {
        current.glassReady = ready
        current.surface?.setGlassReady(ready)
      }
      return GLib.SOURCE_REMOVE
    })
    if (sourceId === 0) {
      entry.glassReady = false
      entry.surface?.setGlassReady(false)
      this.pendingHandoffTransitions.delete(entry.identity.targetId)
    }
  }

  /**
   * Applies draw readiness immediately and takes ownership of the presentation
   * revision, so a deferred status update queued earlier cannot overwrite it.
   *
   * Advancing the revision invalidates every idle already queued by
   * `setTargetGlassReady`, because those compare their captured revision for
   * equality. The application's own revision counter is one behind afterwards,
   * so its next status update is skipped and the one after it resumes — brief,
   * and only for a panel that was just confirmed drawn anyway.
   */
  private applyGlassReadyNow(entry: SurfaceEntry, ready: boolean): void {
    this.latestPresentationRevision += 1
    entry.glassReady = ready
    entry.surface?.setGlassReady(ready)
  }

  private reconcile(): void {
    if (!this.running || this.removalInProgress) return
    const monitors = this.currentMonitors()
    this.syncMonitorConnectorSignals(monitors)
    const candidates = monitors.map((monitor) =>
      Object.freeze({
        connector: this.monitorConnector(monitor),
        value: monitor,
      })
    )
    this.targetResolution = resolveMonitorTarget(
      this.panelDefinition.monitorTarget,
      candidates,
    )
    const current = this.panelDefinition.enabled
      ? this.targetResolution.eligible
      : []
    const changes = reconcileMonitorOwnership(
      new Set(
        [...this.entries.values()].map(({ monitor }) => monitor),
      ),
      current,
    )
    const identityChanges = [...this.entries.values()]
      .filter((entry) => {
        const connector = this.monitorConnector(entry.monitor)
        return current.includes(entry.monitor) &&
          connector !== null &&
          connector !== entry.connector
      })
      .map(({ monitor }) => monitor)
    const removedMonitors = new Set([
      ...changes.removed,
      ...identityChanges,
    ])
    const removed: SurfaceEntry[] = []

    for (const monitor of removedMonitors) {
      const entry = this.entryForMonitor(monitor)
      if (!entry) continue
      entry.visibilityCoordinator?.cancel()
      entry.glassReady = false
      entry.surface?.setGlassReady(false)
      if (entry.geometrySignal !== 0) {
        monitor.disconnect(entry.geometrySignal)
      }
      this.entries.delete(entry.identity.instanceId)
      this.retiredSurfaces.add(entry)
      removed.push(entry)
    }

    if (removed.length > 0) {
      this.removalInProgress = true
      void this.emitTargets().finally(() => {
        for (const entry of removed) {
          if (this.retiredSurfaces.delete(entry)) {
            this.releaseHiddenSurface(entry)
          }
        }
        this.removalInProgress = false
        if (this.running) this.reconcile()
      })
      return
    }

    const allocatedIds = new Set(
      [...this.entries.values()].map(({ outputId }) => outputId),
    )
    let addedSurface = false

    for (const monitor of changes.added) {
      const index = current.indexOf(monitor)
      const baseId = normalizeOutputId(monitor.get_connector(), index)
      const outputId = this.allocateOutputId(baseId, allocatedIds)
      allocatedIds.add(outputId)
      const identity = createDashPanelTargetIdentity(
        this.panelDefinition.id,
        outputId,
      )
      const lifetime = ++this.nextLifetime
      const connector = this.monitorConnector(monitor) ?? outputId
      const attachmentStatus = this.attachments.get(connector)
      const workspaceState =
        attachmentStatus?.workspaceState ?? "normal"
      const attachment: BarAttachment =
        attachmentStatus?.attachment ?? "floating"
      const resolutions = this.geometryResolutionsForMonitor(monitor)
      const geometry = attachment === "attached"
        ? resolutions.attached.geometry
        : resolutions.floating.geometry
      const workspace = this.workspaceForConnector(connector)
      const surface = workspaceState === "fullscreen"
        ? null
        : BarSurface({
            application: this.application,
            monitor,
            namespace: identity.namespace,
            surfaceId: identity.surfaceId,
            edge: this.panelDefinition.edge,
            geometry,
            workspace,
            clock: this.clock,
          })
      const entry: SurfaceEntry = {
        identity,
        panel: this.panelDefinition,
        monitor,
        outputId,
        connector,
        geometry,
        attachment,
        attachmentReason: attachmentStatus?.reason ??
          "active-workspace-not-maximized",
        workspace,
        glassReady: false,
        lifetime,
        surface,
        floatingResolution: resolutions.floating,
        attachedResolution: resolutions.attached,
        geometrySignal: 0,
        recreation: "settled",
        workspaceState,
        visibilityState: workspaceState === "fullscreen"
          ? "hidden-fullscreen"
          : visibleState(attachment),
        visibilityRevision: 0,
        visibilityTransition: null,
        visibilityInput: workspaceState === "fullscreen"
          ? "absent"
          : "active",
        visibilityDestination: workspaceState === "fullscreen"
          ? "hidden"
          : attachment,
        visibilityFallbackReason: null,
        visibilityRetention: workspaceState === "fullscreen"
          ? "released"
          : "live",
        hiddenRetentionSource: 0,
        visibilityCoordinator: null,
      }
      entry.visibilityCoordinator =
        new LatestVisibilityCoordinator<MonitorWorkspaceState>(
          (state, revision) =>
            this.reconcileVisibility(entry, state, revision),
          (revision) => {
            entry.visibilityRevision = revision
            this.pendingVisibilityTransitions.delete(
              entry.identity.targetId,
            )
          },
          () => {
            entry.visibilityFallbackReason =
              "visibility-reconcile-failed"
          },
        )
      this.entries.set(identity.instanceId, entry)
      this.connectGeometrySignal(entry)
      addedSurface = true
    }
    if (addedSurface) void this.emitTargets()
  }

  private async recreateSurfacesForEdge(): Promise<void> {
    this.pendingHandoffTransitions.clear()
    this.pendingVisibilityTransitions.clear()
    const entries = [...this.entries.values()]
    for (const entry of entries) {
      entry.recreation = "retiring"
      entry.glassReady = false
      entry.surface?.setGlassReady(false)
    }
    await this.emitTargets()

    for (const entry of entries) {
      if (this.entries.get(entry.identity.instanceId) !== entry) continue
      if (entry.geometrySignal !== 0) {
        entry.monitor.disconnect(entry.geometrySignal)
        entry.geometrySignal = 0
      }
      this.releaseHiddenSurface(entry)
      entry.recreation = "creating"
      entry.panel = this.panelDefinition
      const resolutions = this.geometryResolutionsForMonitor(entry.monitor)
      entry.floatingResolution = resolutions.floating
      entry.attachedResolution = resolutions.attached
      entry.geometry = entry.attachment === "attached"
        ? resolutions.attached.geometry
        : resolutions.floating.geometry
      entry.lifetime = ++this.nextLifetime
      entry.surface = entry.visibilityState === "hidden-fullscreen"
        ? null
        : BarSurface({
            application: this.application,
            monitor: entry.monitor,
            namespace: entry.identity.namespace,
            surfaceId: entry.identity.surfaceId,
            edge: this.panelDefinition.edge,
            geometry: entry.geometry,
            workspace: entry.workspace,
            clock: this.clock,
          })
      entry.visibilityRetention = entry.surface ? "live" : "released"
      this.connectGeometrySignal(entry)
      entry.recreation = "settled"
    }
    await this.emitTargets()
  }

  private connectGeometrySignal(entry: SurfaceEntry): void {
    const lifetime = entry.lifetime
    entry.geometrySignal = entry.monitor.connect(
      "notify::geometry",
      () => {
        const current = this.entries.get(entry.identity.instanceId)
        if (current !== entry || current.lifetime !== lifetime) return
        const resolutions = this.geometryResolutionsForMonitor(entry.monitor)
        current.floatingResolution = resolutions.floating
        current.attachedResolution = resolutions.attached
        const nextGeometry = current.attachment === "attached"
          ? resolutions.attached.geometry
          : resolutions.floating.geometry
        if (barGeometryEquals(current.geometry, nextGeometry)) return
        current.glassReady = false
        current.surface?.setGlassReady(false)
        this.pendingHandoffTransitions.delete(current.identity.targetId)
        current.geometry = nextGeometry
        current.surface?.setGeometry(nextGeometry)
        void this.emitTargets()
      },
    )
  }

  private workspaceForConnector(connector: string): BarWorkspaceView {
    if (!this.workspaceAvailable) return UNAVAILABLE_WORKSPACE
    return workspaceView(this.workspaces.get(connector) ?? null)
  }

  private currentMonitors(): Gdk.Monitor[] {
    const result: Gdk.Monitor[] = []
    for (let index = 0; index < this.monitors.get_n_items(); index += 1) {
      const monitor = this.monitors.get_item(index)
      if (monitor) result.push(monitor)
    }
    return result
  }

  private monitorConnector(monitor: Gdk.Monitor): string | null {
    const connector = monitor.get_connector()?.trim()
    return connector || null
  }

  private syncMonitorConnectorSignals(monitors: readonly Gdk.Monitor[]): void {
    const current = new Set(monitors)
    for (const [monitor, signal] of this.monitorConnectorSignals) {
      if (current.has(monitor)) continue
      monitor.disconnect(signal)
      this.monitorConnectorSignals.delete(monitor)
    }
    for (const monitor of monitors) {
      if (this.monitorConnectorSignals.has(monitor)) continue
      const signal = monitor.connect("notify::connector", () => {
        if (this.running) this.reconcile()
      })
      this.monitorConnectorSignals.set(monitor, signal)
    }
  }

  private entryForMonitor(monitor: Gdk.Monitor): SurfaceEntry | null {
    return [...this.entries.values()].find(
      (entry) => entry.monitor === monitor,
    ) ?? null
  }

  private allocateOutputId(baseId: string, allocated: Set<string>): string {
    if (!allocated.has(baseId)) return baseId
    let suffix = 2
    while (allocated.has(`${baseId}-${suffix}`)) suffix += 1
    return `${baseId}-${suffix}`
  }

  private async emitTargets(): Promise<void> {
    await this.targetEmission.request()
  }

  private async emitTargetsOnce(): Promise<void> {
    const targets = this.glassTargets
    const targetIds = new Set(targets.map(({ id }) => id))
    const handoffTargetIds = generationHandoffTargets(
      [...this.entries.values()]
        .filter((entry) =>
          entry.glassReady && this.entryFluidGlassEligible(entry)
        )
        .map(({ identity }) => identity.targetId),
      [...targetIds],
    )
    const transitions = new Map(
      handoffTargetIds.flatMap((targetId) => {
        const transition = this.pendingHandoffTransitions.get(targetId)
        return transition ? [[targetId, transition] as const] : []
      }),
    )
    const morphs = Object.freeze(
      [...transitions.values()]
        .flatMap((transition) => transition.morph
          ? [transition.morph]
          : [])
        .sort((left, right) =>
          left.targetId.localeCompare(right.targetId)
        ),
    )
    const pendingVisibility = new Map(
      [...this.pendingVisibilityTransitions]
        .filter(([targetId, pending]) =>
          targetIds.has(targetId) &&
          this.entries.get(pending.entry.identity.instanceId) ===
            pending.entry &&
          pending.entry.lifetime === pending.lifetime &&
          pending.entry.visibilityRevision === pending.revision
        ),
    )
    const visibilityTransitions = Object.freeze(
      [...pendingVisibility.values()]
        .map(({ request }) => request)
        .sort((left, right) =>
          left.targetId.localeCompare(right.targetId)
        ),
    )
    const update = Object.freeze({
      targets,
      handoffTargetIds,
      morphs,
      visibilityTransitions,
    })
    const results = await Promise.allSettled(
      [...this.targetListeners].map((listener) =>
        Promise.resolve(listener(update)),
      ),
    )
    const accepted = new Set(
      results.flatMap((result) =>
        result.status === "fulfilled"
          ? result.value.acceptedHandoffTargetIds
          : []
      ),
    )
    const acceptedMorphs = new Map(
      results.flatMap((result) =>
        result.status === "fulfilled"
          ? (result.value.acceptedMorphs ?? []).map(
              (morph) => [morph.transitionId, morph] as const,
            )
          : []
      ),
    )
    const acceptedVisibility = new Map(
      results.flatMap((result) =>
        result.status === "fulfilled"
          ? (result.value.acceptedVisibilityTransitions ?? []).map(
              (transition) =>
                [transition.transitionId, transition] as const,
            )
          : []
      ),
    )
    for (const [targetId, transition] of transitions) {
      if (this.pendingHandoffTransitions.get(targetId) !== transition) continue
      this.pendingHandoffTransitions.delete(targetId)
      const current = this.entries.get(transition.entry.identity.instanceId)
      if (
        current !== transition.entry ||
        current.lifetime !== transition.lifetime
      ) {
        continue
      }
      if (!accepted.has(targetId)) {
        current.glassReady = false
        current.surface?.setGlassReady(false)
      }
      const morph = transition.morph
        ? acceptedMorphs.get(transition.morph.transitionId)
        : null
      if (morph && transition.prepareAfterAcceptance) {
        await current.surface?.prepareMorph(transition.geometry)
        if (
          this.entries.get(current.identity.instanceId) !== current ||
          current.lifetime !== transition.lifetime
        ) {
          continue
        }
      }
      if (
        !morph ||
        !current.surface?.startMorph(morph, transition.geometry)
      ) {
        current.surface?.setGeometry(transition.geometry)
      }
    }
    for (const [targetId, pending] of pendingVisibility) {
      if (
        this.pendingVisibilityTransitions.get(targetId) !== pending
      ) {
        continue
      }
      this.pendingVisibilityTransitions.delete(targetId)
      const entry = this.entries.get(
        pending.entry.identity.instanceId,
      )
      if (
        entry !== pending.entry ||
        entry.lifetime !== pending.lifetime ||
        entry.visibilityRevision !== pending.revision ||
        !entry.surface
      ) {
        continue
      }
      const accepted = acceptedVisibility.get(
        pending.request.transitionId,
      )
      if (!accepted) {
        entry.visibilityFallbackReason =
          "visibility-transition-unavailable"
        if (pending.request.direction === "hide") {
          this.completeHide(entry, pending.revision)
        } else {
          this.completeReveal(entry, pending.destinationGeometry)
        }
        continue
      }
      entry.visibilityTransition = accepted
      entry.visibilityFallbackReason = null
      // Claim the newest presentation revision so a status idle queued before
      // this acceptance cannot land afterwards and drop the panel back to
      // neutral in the middle of its transition.
      this.applyGlassReadyNow(entry, true)
      if (
        !entry.surface.startVisibility(
          accepted,
          (cancelled) => {
            if (
              this.entries.get(entry.identity.instanceId) !== entry ||
              entry.visibilityRevision !== pending.revision
            ) {
              return
            }
            // A cancelled transition still has to reach its endpoint. The
            // surface has already been snapped to its resting geometry, so
            // leaving the entry in `hiding`/`revealing-*` would strand it with
            // an input state that no longer describes the panel on screen.
            if (cancelled) {
              entry.visibilityFallbackReason =
                "visibility-transition-cancelled"
            }
            if (accepted.direction === "hide") {
              void this.completeHide(entry, pending.revision)
            } else {
              this.completeReveal(
                entry,
                pending.destinationGeometry,
              )
            }
          },
        )
      ) {
        if (accepted.direction === "hide") {
          this.completeHide(entry, pending.revision)
        } else {
          this.completeReveal(entry, pending.destinationGeometry)
        }
      }
    }
  }

  private geometryResolutionsForMonitor(monitor: Gdk.Monitor): Readonly<{
    floating: BarGeometryResolution
    attached: BarGeometryResolution
  }> {
    const monitorGeometry = monitor.get_geometry()
    const size = Object.freeze({
      width: monitorGeometry.width,
      height: monitorGeometry.height,
    })
    return Object.freeze({
      floating: resolveBarGeometry(
        "floating",
        this.panelDefinition.edge,
        size,
        this.panelDefinition.floatingGeometry,
      ),
      attached: resolveBarGeometry(
        "attached",
        this.panelDefinition.edge,
        size,
        this.panelDefinition.floatingGeometry,
      ),
    })
  }

  private async reconcileVisibility(
    entry: SurfaceEntry,
    workspaceState: MonitorWorkspaceState,
    revision: number,
  ): Promise<void> {
    this.pendingVisibilityTransitions.delete(
      entry.identity.targetId,
    )
    if (workspaceState === "fullscreen") {
      await this.beginHide(entry, revision)
      return
    }
    const attachment: BarAttachment =
      workspaceState === "maximized" ? "attached" : "floating"
    entry.attachment = attachment
    entry.attachmentReason = attachment === "attached"
      ? "active-workspace-maximized"
      : "active-workspace-not-maximized"
    const geometry = attachment === "attached"
      ? entry.attachedResolution.geometry
      : entry.floatingResolution.geometry
    if (!geometry) {
      entry.visibilityFallbackReason =
        "destination-geometry-unavailable"
      entry.visibilityState = "hidden-fullscreen"
      this.releaseHiddenSurface(entry)
      entry.visibilityInput = "absent"
      entry.visibilityDestination = null
      await this.emitTargets()
      return
    }
    if (
      entry.visibilityState === "hidden-fullscreen" ||
      entry.visibilityState === "hiding" ||
      !entry.surface
    ) {
      await this.beginReveal(entry, geometry, revision)
      return
    }
    entry.visibilityState = visibleState(attachment)
    entry.visibilityDestination = attachment
    entry.visibilityInput = "active"
    this.transitionEntryToGeometry(entry, geometry)
    await this.emitTargets()
  }

  private async beginHide(
    entry: SurfaceEntry,
    revision: number,
  ): Promise<void> {
    const surface = entry.surface
    if (!surface) {
      entry.visibilityState = "hidden-fullscreen"
      entry.visibilityInput = "absent"
      entry.visibilityDestination = "hidden"
      entry.visibilityTransition = null
      return
    }
    const current = surface.currentVisual()
    if (!current || !entry.geometry) {
      this.completeHide(entry, revision)
      return
    }
    entry.visibilityState = "hiding"
    entry.visibilityDestination = "hidden"
    entry.visibilityInput = "active"
    entry.visibilityTransition = null
    surface.prepareVisibility(
      "hide",
      entry.geometry,
      current.offset,
      current.opacity,
    )
    // Draw readiness is deliberately not part of this gate. Every republish
    // briefly clears it for targets without a handoff, and requiring it here
    // made an unrelated monitor's publish turn this hide into a hard pop after
    // prepareVisibility had already released the exclusive zone.
    const canAnimate =
      surface.animationsEnabled() &&
      this.entryFluidGlassEligible(entry) &&
      this.fluidGlassStatus().visibilityTransitionSupported
    if (!canAnimate) {
      entry.visibilityFallbackReason = surface.animationsEnabled()
        ? "visibility-transition-unavailable"
        : "reduced-motion"
      this.completeHide(entry, revision)
      return
    }
    const monitor = entry.monitor.get_geometry()
    const request: SurfaceVisibilityRequest = Object.freeze({
      targetId: entry.identity.targetId,
      transitionId: `dash-visibility-${++this.nextTransition}`,
      direction: "hide",
      edge: entry.panel.edge,
      sourceRect: current.rect,
      sourceRadius: current.radius,
      travel: outwardTravel(
        entry.panel.edge,
        { width: monitor.width, height: monitor.height },
        current.rect,
      ),
      durationMs: DASH_PANEL_VISIBILITY_DURATION_MS,
      easing: DASH_PANEL_VISIBILITY_EASING,
      output: entry.connector,
      namespace: entry.identity.namespace,
    })
    this.pendingVisibilityTransitions.set(
      entry.identity.targetId,
      {
        entry,
        lifetime: entry.lifetime,
        revision,
        request,
        destinationGeometry: entry.geometry,
      },
    )
    await this.emitTargets()
  }

  private async beginReveal(
    entry: SurfaceEntry,
    geometry: BarGeometry,
    revision: number,
  ): Promise<void> {
    // Claim any surface still held by the hidden grace period before reading
    // its visual, so the reveal continues from where the hide left off instead
    // of racing the compositor to map a replacement.
    this.cancelHiddenRetention(entry)
    entry.visibilityRetention = "live"
    const previousSurface = entry.surface
    const previousVisual = previousSurface?.currentVisual() ?? null
    if (!entry.surface) {
      entry.lifetime = ++this.nextLifetime
      entry.surface = BarSurface({
        application: this.application,
        monitor: entry.monitor,
        namespace: entry.identity.namespace,
        surfaceId: entry.identity.surfaceId,
        edge: entry.panel.edge,
        geometry,
        workspace: entry.workspace,
        clock: this.clock,
      })
      entry.geometry = geometry
    }
    entry.geometry = geometry
    if (!previousSurface) {
      entry.glassReady = false
      entry.surface.setGlassReady(false)
    }
    entry.visibilityState = geometry.attachment === "attached"
      ? "revealing-attached"
      : "revealing-floating"
    entry.visibilityDestination = geometry.attachment
    entry.visibilityInput = "empty"
    entry.visibilityTransition = null
    const monitor = entry.monitor.get_geometry()
    const travel = outwardTravel(
      entry.panel.edge,
      { width: monitor.width, height: monitor.height },
      geometry.monitorRect,
    )
    const hiddenOffset = entry.panel.edge === "top"
      ? { x: 0, y: -travel }
      : entry.panel.edge === "bottom"
        ? { x: 0, y: travel }
        : entry.panel.edge === "left"
          ? { x: -travel, y: 0 }
          : { x: travel, y: 0 }
    entry.surface.prepareVisibility(
      "reveal",
      geometry,
      previousVisual?.offset ?? hiddenOffset,
      previousVisual?.opacity ?? 0,
    )
    const canAnimate =
      entry.surface.animationsEnabled() &&
      this.entryFluidGlassEligible(entry) &&
      this.fluidGlassStatus().visibilityTransitionSupported
    if (!canAnimate) {
      entry.visibilityFallbackReason =
        entry.surface.animationsEnabled()
          ? "visibility-transition-unavailable"
          : "reduced-motion"
      this.completeReveal(entry, geometry)
      await this.emitTargets()
      return
    }
    const request: SurfaceVisibilityRequest = Object.freeze({
      targetId: entry.identity.targetId,
      transitionId: `dash-visibility-${++this.nextTransition}`,
      direction: "reveal",
      edge: entry.panel.edge,
      sourceRect: geometry.monitorRect,
      sourceRadius: geometry.corners.topLeft,
      travel,
      durationMs: DASH_PANEL_VISIBILITY_DURATION_MS,
      easing: DASH_PANEL_VISIBILITY_EASING,
      output: entry.connector,
      namespace: entry.identity.namespace,
    })
    this.pendingVisibilityTransitions.set(
      entry.identity.targetId,
      {
        entry,
        lifetime: entry.lifetime,
        revision,
        request,
        destinationGeometry: geometry,
      },
    )
    await this.emitTargets()
  }

  /**
   * Stops a pending grace-period release without touching the surface.
   *
   * Used when a reveal claims a retained surface: the panel is about to be
   * live again, so the scheduled destruction must not fire behind it.
   */
  private cancelHiddenRetention(entry: SurfaceEntry): void {
    if (entry.hiddenRetentionSource !== 0) {
      GLib.source_remove(entry.hiddenRetentionSource)
      entry.hiddenRetentionSource = 0
    }
  }

  /**
   * Releases a hidden panel's layer surface immediately.
   *
   * Anything that ends a surface lifetime outright — monitor removal, panel
   * recreation, unresolvable geometry, shutdown — goes through here so a
   * pending grace timer can never outlive the surface it refers to.
   */
  private releaseHiddenSurface(entry: SurfaceEntry): void {
    this.cancelHiddenRetention(entry)
    entry.surface?.destroy()
    entry.surface = null
    entry.visibilityRetention = "released"
    if (entry.visibilityState === "hidden-fullscreen") {
      entry.visibilityInput = "absent"
    }
  }

  private completeHide(
    entry: SurfaceEntry,
    revision: number,
  ): void {
    if (
      this.entries.get(entry.identity.instanceId) !== entry ||
      entry.visibilityRevision !== revision
    ) {
      return
    }
    entry.surface?.setInputEmpty()
    entry.visibilityInput = "empty"
    entry.visibilityState = "hidden-fullscreen"
    entry.visibilityDestination = "hidden"
    entry.visibilityTransition = null
    entry.glassReady = false
    this.pendingHandoffTransitions.delete(entry.identity.targetId)
    this.pendingVisibilityTransitions.delete(entry.identity.targetId)
    const retirement = this.emitTargets()
    void retirement.then(() => {
      if (
        this.entries.get(entry.identity.instanceId) !== entry ||
        entry.visibilityRevision !== revision ||
        entry.visibilityState !== "hidden-fullscreen"
      ) {
        return
      }
      if (!entry.surface) {
        entry.visibilityRetention = "released"
        entry.visibilityInput = "absent"
        return
      }
      // The Fluid Glass target is already retired; only the layer surface is
      // held, so the plugin keeps no resources for a hidden panel.
      this.cancelHiddenRetention(entry)
      entry.visibilityRetention = "grace"
      entry.hiddenRetentionSource = GLib.timeout_add(
        GLib.PRIORITY_DEFAULT,
        DASH_PANEL_HIDDEN_RETENTION_MS,
        () => {
          entry.hiddenRetentionSource = 0
          if (
            this.entries.get(entry.identity.instanceId) === entry &&
            entry.visibilityRevision === revision &&
            entry.visibilityState === "hidden-fullscreen"
          ) {
            this.releaseHiddenSurface(entry)
          }
          return GLib.SOURCE_REMOVE
        },
      )
      if (entry.hiddenRetentionSource === 0) {
        this.releaseHiddenSurface(entry)
      }
    })
  }

  private completeReveal(
    entry: SurfaceEntry,
    geometry: BarGeometry,
  ): void {
    const geometryChanged = !barGeometryEquals(entry.geometry, geometry)
    this.cancelHiddenRetention(entry)
    entry.visibilityRetention = entry.surface ? "live" : "released"
    entry.visibilityState = visibleState(geometry.attachment)
    entry.visibilityDestination = geometry.attachment
    entry.visibilityInput = "active"
    entry.visibilityTransition = null
    if (geometryChanged) {
      const result = this.transitionEntryToGeometry(entry, geometry)
      if (result !== "unchanged") void this.emitTargets()
    } else {
      entry.surface?.setGeometry(geometry)
    }
  }

  private serializeGeometry(
    identity: DashPanelTargetIdentity,
    geometry: BarGeometry | null,
  ): BarStatus["outputs"][number]["geometry"] {
    if (!geometry) return null
    const target = barGlassTarget(identity, geometry)
    return Object.freeze({
      edge: geometry.edge,
      orientation: geometry.orientation,
      anchors: geometry.anchors,
      margins: geometry.margins,
      thickness: geometry.thickness,
      primarySpan: geometry.primarySpan,
      visibleSpan: geometry.edgeRect.span,
      reservedExtent: barReservedExtent(geometry),
      envelopeExtent: geometry.envelopeExtent,
      monitorRect: geometry.monitorRect,
      surfaceRect: geometry.surfaceRect,
      cornerRadii: geometry.corners,
      fluidGlassShape: target.shape.kind,
    })
  }

  private serializeGeometryResolution(
    identity: DashPanelTargetIdentity,
    resolution: BarGeometryResolution,
  ): BarStatus["outputs"][number]["resolvedFloatingGeometry"] {
    return Object.freeze({
      state: resolution.state,
      reason: resolution.reason,
      geometry: this.serializeGeometry(identity, resolution.geometry),
    })
  }

  private transitionEntryToGeometry(
    entry: SurfaceEntry,
    geometry: BarGeometry | null,
  ): "unchanged" | "immediate" | "deferred" {
    if (barGeometryEquals(entry.geometry, geometry)) return "unchanged"
    const sourceGeometry = entry.geometry
    const handoffTargetIds = attachmentHandoffTargets(
      entry.identity.targetId,
      entry.glassReady && this.entryFluidGlassEligible(entry),
      geometry !== null,
    )
    entry.geometry = geometry
    if (handoffTargetIds.length > 0 && geometry) {
      const outputLocal =
        geometry.edge === "bottom" || geometry.edge === "right"
      const outputLocalSupported =
        this.fluidGlassStatus()
          .presentationOutputLocalMorphSupported
      const morph = (
          entry.surface?.animationsEnabled() &&
          sourceGeometry &&
          (!outputLocal || outputLocalSupported)
        )
        ? Object.freeze({
            targetId: entry.identity.targetId,
            transitionId: `dash-morph-${++this.nextTransition}`,
            durationMs: BAR_ATTACHMENT_MORPH_DURATION_MS,
            easing: BAR_ATTACHMENT_MORPH_EASING,
            ...(outputLocal
              ? {
                  coordinateSpace: "output-local" as const,
                  source: Object.freeze({
                    rect: sourceGeometry.monitorRect,
                    radius: sourceGeometry.corners.topLeft,
                  }),
                  destination: Object.freeze({
                    rect: geometry.monitorRect,
                    radius: geometry.corners.topLeft,
                  }),
                }
              : {}),
          })
        : null
      const transition: PendingHandoffTransition = {
        entry,
        lifetime: entry.lifetime,
        geometry,
        morph,
        prepareAfterAcceptance: outputLocal && morph !== null,
      }
      for (const targetId of handoffTargetIds) {
        this.pendingHandoffTransitions.set(targetId, transition)
      }
      if (morph && !transition.prepareAfterAcceptance) {
        void entry.surface?.prepareMorph(geometry).then(() => {
          if (
            this.pendingHandoffTransitions.get(entry.identity.targetId) ===
              transition
          ) {
            void this.emitTargets()
          }
        })
        return "deferred"
      }
      if (morph) {
        return "immediate"
      }
      return "immediate"
    }

    entry.glassReady = false
    entry.surface?.setGlassReady(false)
    this.pendingHandoffTransitions.delete(entry.identity.targetId)
    entry.surface?.setGeometry(geometry)
    return "immediate"
  }

  private entryFluidGlassEligible(entry: SurfaceEntry): boolean {
    return (
      entry.geometry !== null &&
      panelFluidGlassEligible(
        entry.panel,
        this.globalFluidGlassEnabled,
      )
    )
  }

  private cancelGlassPresentation(): void {
    this.pendingHandoffTransitions.clear()
    // Requests that were still waiting on the plugin have no tick callback to
    // cancel, so drive each one to its endpoint by hand. Dropping them would
    // leave the panel in `hiding`/`revealing-*` with an empty input region and
    // no remaining path back to a settled state.
    const pending = [...this.pendingVisibilityTransitions.values()]
    this.pendingVisibilityTransitions.clear()
    for (const request of pending) {
      const entry = this.entries.get(request.entry.identity.instanceId)
      if (
        entry !== request.entry ||
        entry.lifetime !== request.lifetime ||
        entry.visibilityRevision !== request.revision
      ) {
        continue
      }
      entry.visibilityFallbackReason = "glass-presentation-cancelled"
      if (request.request.direction === "hide") {
        this.completeHide(entry, request.revision)
      } else {
        this.completeReveal(entry, request.destinationGeometry)
      }
    }
    for (const entry of this.entries.values()) {
      entry.glassReady = false
      entry.surface?.setGlassReady(false)
      entry.surface?.setGeometry(entry.geometry)
    }
  }

  /**
   * Applies a new attachment state to one monitor.
   *
   * The surface and the glass target are updated from the same resolved
   * geometry, so the widget and the compositor material cannot describe
   * different rectangles.
   */
  setMonitorAttachment(connector: string, attachment: BarAttachment): boolean {
    let emitImmediately = false
    for (const entry of this.entries.values()) {
      if (entry.connector !== connector) continue
      if (entry.attachment === attachment) continue
      entry.attachment = attachment
      const geometry = attachment === "attached"
        ? entry.attachedResolution.geometry
        : entry.floatingResolution.geometry
      const result = this.transitionEntryToGeometry(entry, geometry)
      emitImmediately = result === "immediate" || emitImmediately
    }
    return emitImmediately
  }

}
