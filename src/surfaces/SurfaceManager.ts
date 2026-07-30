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
} from "../services/fluidglass/types.ts"
import type { HyprlandStatus } from "../services/hyprland/types.ts"
import type { MonitorAttachmentReason } from "../services/hyprland/monitorAttachment.ts"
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

interface SurfaceEntry {
  identity: DashPanelTargetIdentity
  panel: DashPanelDefinition
  monitor: Gdk.Monitor
  outputId: string
  connector: string
  surface: BarSurfaceHandle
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

export interface SurfaceTargetUpdateResult {
  readonly acceptedHandoffTargetIds: readonly string[]
  readonly acceptedMorphs?: readonly FluidGlassPresentationMorph[]
}

interface PendingHandoffTransition {
  readonly entry: SurfaceEntry
  readonly lifetime: number
  readonly geometry: BarGeometry
  readonly morph: SurfaceMorphRequest | null
  readonly prepareAfterAcceptance: boolean
}

export class SurfaceManager {
  private readonly entries = new Map<string, SurfaceEntry>()
  private readonly monitors: Gio.ListModel<Gdk.Monitor>
  private readonly monitorConnectorSignals = new Map<Gdk.Monitor, number>()
  private readonly targetListeners = new Set<SurfaceTargetListener>()
  private readonly pendingHandoffTargetIds = new Set<string>()
  private readonly pendingHandoffTransitions =
    new Map<string, PendingHandoffTransition>()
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
          presentation: entry.glassReady ? "glass" as const : "neutral" as const,
          fluidGlass,
          workspace: entry.workspace,
          attachment: entry.attachment,
          attachmentReason: entry.attachmentReason,
          edge: entry.panel.edge,
          orientation: panelOrientation(entry.panel.edge),
          recreation: entry.recreation,
          transition: entry.surface.transitionStatus(),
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
    const runtimeInstanceIds = Object.freeze(
      outputs.map(({ instanceId }) => instanceId),
    )
    return Object.freeze({
      count: outputs.length,
      glass,
      neutral: outputs.length - glass,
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
      entry.glassReady = false
      entry.surface.destroy()
      if (entry.geometrySignal !== 0) {
        entry.monitor.disconnect(entry.geometrySignal)
      }
    }
    this.entries.clear()
    this.pendingHandoffTargetIds.clear()
    this.pendingHandoffTransitions.clear()
    this.attachments.clear()
    this.workspaces.clear()
    this.workspaceAvailable = false
    for (const entry of this.retiredSurfaces) {
      entry.surface.destroy()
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
      entry.surface.setWorkspace(next)
      const attachment = this.attachments.get(entry.connector)
      entry.attachmentReason = attachment?.reason ??
        "active-workspace-not-maximized"
      geometryChanged = this.setMonitorAttachment(
        entry.connector,
        attachment?.attachment ?? "floating",
      ) || geometryChanged
    }
    if (geometryChanged) void this.emitTargets()
  }

  setClockStatus(status: BarClockView): void {
    this.clock = Object.freeze({ ...status })
    for (const entry of this.entries.values()) {
      entry.surface.setClock(this.clock)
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
        current.surface.setGlassReady(ready)
      }
      return GLib.SOURCE_REMOVE
    })
    if (sourceId === 0) {
      entry.glassReady = false
      entry.surface.setGlassReady(false)
      this.pendingHandoffTargetIds.delete(entry.identity.targetId)
      this.pendingHandoffTransitions.delete(entry.identity.targetId)
    }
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
      entry.glassReady = false
      entry.surface.setGlassReady(false)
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
            entry.surface.destroy()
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
      const attachment: BarAttachment =
        attachmentStatus?.attachment ?? "floating"
      const resolutions = this.geometryResolutionsForMonitor(monitor)
      const geometry = attachment === "attached"
        ? resolutions.attached.geometry
        : resolutions.floating.geometry
      const workspace = this.workspaceForConnector(connector)
      const surface = BarSurface({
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
      }
      this.entries.set(identity.instanceId, entry)
      this.connectGeometrySignal(entry)
      addedSurface = true
    }
    if (addedSurface) void this.emitTargets()
  }

  private async recreateSurfacesForEdge(): Promise<void> {
    this.pendingHandoffTargetIds.clear()
    this.pendingHandoffTransitions.clear()
    const entries = [...this.entries.values()]
    for (const entry of entries) {
      entry.recreation = "retiring"
      entry.glassReady = false
      entry.surface.setGlassReady(false)
    }
    await this.emitTargets()

    for (const entry of entries) {
      if (this.entries.get(entry.identity.instanceId) !== entry) continue
      if (entry.geometrySignal !== 0) {
        entry.monitor.disconnect(entry.geometrySignal)
        entry.geometrySignal = 0
      }
      entry.surface.destroy()
      entry.recreation = "creating"
      entry.panel = this.panelDefinition
      const resolutions = this.geometryResolutionsForMonitor(entry.monitor)
      entry.floatingResolution = resolutions.floating
      entry.attachedResolution = resolutions.attached
      entry.geometry = entry.attachment === "attached"
        ? resolutions.attached.geometry
        : resolutions.floating.geometry
      entry.lifetime = ++this.nextLifetime
      entry.surface = BarSurface({
        application: this.application,
        monitor: entry.monitor,
        namespace: entry.identity.namespace,
        surfaceId: entry.identity.surfaceId,
        edge: this.panelDefinition.edge,
        geometry: entry.geometry,
        workspace: entry.workspace,
        clock: this.clock,
      })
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
        current.surface.setGlassReady(false)
        this.pendingHandoffTargetIds.delete(current.identity.targetId)
        this.pendingHandoffTransitions.delete(current.identity.targetId)
        current.geometry = nextGeometry
        current.surface.setGeometry(nextGeometry)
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
    const targets = this.glassTargets
    const targetIds = new Set(targets.map(({ id }) => id))
    const transitionTargetIds = Object.freeze(
      [...this.pendingHandoffTargetIds]
        .filter((targetId) => targetIds.has(targetId))
        .sort((left, right) => left.localeCompare(right)),
    )
    const handoffTargetIds = generationHandoffTargets(
      transitionTargetIds,
      [...this.entries.values()]
        .filter((entry) =>
          entry.glassReady && this.entryFluidGlassEligible(entry)
        )
        .map(({ identity }) => identity.targetId),
      [...targetIds],
    )
    this.pendingHandoffTargetIds.clear()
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
    const update = Object.freeze({ targets, handoffTargetIds, morphs })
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
        current.surface.setGlassReady(false)
      }
      const morph = transition.morph
        ? acceptedMorphs.get(transition.morph.transitionId)
        : null
      if (morph && transition.prepareAfterAcceptance) {
        await current.surface.prepareMorph(transition.geometry)
        if (
          this.entries.get(current.identity.instanceId) !== current ||
          current.lifetime !== transition.lifetime
        ) {
          continue
        }
      }
      if (!morph || !current.surface.startMorph(morph, transition.geometry)) {
        current.surface.setGeometry(transition.geometry)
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
          entry.surface.animationsEnabled() &&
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
        this.pendingHandoffTargetIds.add(targetId)
        this.pendingHandoffTransitions.set(targetId, transition)
      }
      if (morph && !transition.prepareAfterAcceptance) {
        void entry.surface.prepareMorph(geometry).then(() => {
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
    entry.surface.setGlassReady(false)
    this.pendingHandoffTargetIds.delete(entry.identity.targetId)
    this.pendingHandoffTransitions.delete(entry.identity.targetId)
    entry.surface.setGeometry(geometry)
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
    this.pendingHandoffTargetIds.clear()
    this.pendingHandoffTransitions.clear()
    for (const entry of this.entries.values()) {
      entry.glassReady = false
      entry.surface.setGlassReady(false)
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
