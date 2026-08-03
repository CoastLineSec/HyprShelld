import Gdk from "gi://Gdk?version=4.0"
import Gio from "gi://Gio?version=2.0"
import GLib from "gi://GLib?version=2.0"
import Gtk from "gi://Gtk?version=4.0"

import {
  BarSurface,
  type BarMotionSettings,
  type BarSurfaceHandle,
} from "../bar/BarSurface.tsx"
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
  DASH_PANEL_HIDDEN_RETENTION_MS,
  LatestVisibilityCoordinator,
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
import {
  PRIMARY_DASH_PANEL_ID,
  type DashPanelDefinition,
} from "../dash/types.ts"
import { floatingGeometriesEqual } from "../dash/floatingGeometry.ts"
import {
  monitorTargetsEqual,
  resolveMonitorTarget,
  type MonitorTargetResolution,
} from "../dash/monitorTarget.ts"
import type {
  FluidGlassLayerTarget,
  FluidGlassStatus,
} from "../services/fluidglass/types.ts"
import type { HyprlandStatus } from "../services/hyprland/types.ts"
import type { MonitorAttachmentReason } from "../services/hyprland/monitorAttachment.ts"
import type {
  MonitorWorkspaceState,
} from "../services/hyprland/monitorAttachment.ts"
import { reconcileMonitorOwnership } from "./monitorOwnership.ts"
import { normalizeOutputId } from "./outputId.ts"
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
  visibilityInput: DashPanelInputState
  visibilityRetention: DashPanelRetentionState
  hiddenRetentionSource: number
  visibilityCoordinator:
    LatestVisibilityCoordinator<MonitorWorkspaceState> | null
}

export type SurfaceTargetListener = (
  update: SurfaceTargetUpdate,
) => unknown

export interface SurfaceTargetUpdate {
  readonly targets: readonly FluidGlassLayerTarget[]
}

export class SurfaceManager {
  private readonly entries = new Map<string, SurfaceEntry>()
  private readonly monitors: Gio.ListModel<Gdk.Monitor>
  private readonly monitorConnectorSignals = new Map<Gdk.Monitor, number>()
  private readonly targetListeners = new Set<SurfaceTargetListener>()
  private monitorSignal = 0
  private nextLifetime = 0
  private latestPresentationRevision = 0
  private running = false
  private removalInProgress = false
  private readonly retiredSurfaces = new Set<SurfaceEntry>()
  private clock: BarClockView = UNAVAILABLE_CLOCK
  private workspaceAvailable = false
  private readonly targetResolutions =
    new Map<string, MonitorTargetResolution<Gdk.Monitor>>()
  private workspaces = new Map<string, HyprlandStatus["workspaces"][number]>()
  private attachments = new Map<
    string,
    HyprlandStatus["attachments"][number]
  >()
  private globalFluidGlassEnabled = false
  private motion: BarMotionSettings = Object.freeze({
    enabled: true,
    durationMs: 400,
  })
  private readonly targetEmission: LatestEmissionCoordinator

  constructor(
    private readonly application: Gtk.Application,
    display: Gdk.Display,
    private panelDefinitions: readonly DashPanelDefinition[],
    private readonly fluidGlassStatus: () => FluidGlassStatus,
  ) {
    this.monitors = display.get_monitors() as Gio.ListModel<Gdk.Monitor>
    for (const definition of panelDefinitions) {
      this.targetResolutions.set(
        definition.id,
        resolveMonitorTarget(definition.monitorTarget, []),
      )
    }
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
        const transition = entry.surface?.transitionStatus() ?? Object.freeze({
          state: "settled" as const,
          current: null,
          destination: null,
          envelopeExtent: 0,
          exclusiveZone: 0,
          reducedMotion: false,
        })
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
          outputId: entry.outputId,
          connector: entry.connector,
          namespace: entry.identity.namespace,
          targetId: entry.identity.targetId,
          // A hidden panel is hidden whether or not its surface is still
          // held by the grace period; it is off the output either way.
          presentation:
            entry.surface === null ||
              entry.visibilityState !== "visible"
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
          transition,
          workspaceState: entry.workspaceState,
          visibility: Object.freeze({
            state: entry.visibilityState,
            mapped: entry.surface !== null,
            input: entry.visibilityInput,
            exclusiveZone: transition.exclusiveZone,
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
    return Object.freeze({
      count: outputs.length,
      glass,
      neutral,
      hidden,
      panels: Object.freeze(this.panelDefinitions.map((definition) => {
        const resolution = this.targetResolutions.get(definition.id) ??
          resolveMonitorTarget(definition.monitorTarget, [])
        return Object.freeze({
          id: definition.id,
          displayName: definition.displayName,
          enabled: definition.enabled,
          fluidGlassEnabled: definition.fluidGlassEnabled,
          globalFluidGlassEnabled: this.globalFluidGlassEnabled,
          fluidGlassEligible: panelFluidGlassEligible(
            definition,
            this.globalFluidGlassEnabled,
          ),
          edge: definition.edge,
          orientation: panelOrientation(definition.edge),
          monitorTarget: Object.freeze({
            mode: definition.monitorTarget.mode,
            configuredConnectors: resolution.configuredConnectors,
            resolvedConnectors: resolution.resolvedConnectors,
            unresolvedConnectors: resolution.unresolvedConnectors,
          }),
          floatingGeometry: definition.floatingGeometry,
          runtimeInstanceIds: Object.freeze(
            outputs
              .filter(({ panelId }) => panelId === definition.id)
              .map(({ instanceId }) => instanceId),
          ),
        })
      })),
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
            entry.visibilityState !== "hidden" &&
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

  setAnimations(motion: BarMotionSettings): void {
    if (
      this.motion.enabled === motion.enabled &&
      this.motion.durationMs === motion.durationMs
    ) {
      return
    }
    this.motion = Object.freeze({ ...motion })
    for (const entry of this.entries.values()) {
      entry.surface?.setMotion(this.motion)
    }
  }

  setClockStatus(status: BarClockView): void {
    this.clock = Object.freeze({ ...status })
    for (const entry of this.entries.values()) {
      entry.surface?.setClock(this.clock)
    }
  }

  async setPanelDefinitions(
    definitions: readonly DashPanelDefinition[],
    globalFluidGlassEnabled = this.globalFluidGlassEnabled,
  ): Promise<void> {
    if (!definitions.some(({ id }) => id === PRIMARY_DASH_PANEL_ID)) {
      throw new Error("The collection must contain the primary Dash Panel")
    }
    const previous = new Map(
      this.panelDefinitions.map((definition) => [definition.id, definition]),
    )
    const next = new Map(
      definitions.map((definition) => [definition.id, definition]),
    )
    const globalChanged =
      globalFluidGlassEnabled !== this.globalFluidGlassEnabled

    // Per-definition change assessment before anything mutates, so one
    // panel's edge change never recreates another panel's surfaces.
    const edgeChangedIds: DashPanelDefinition["id"][] = []
    const geometryChangedIds: DashPanelDefinition["id"][] = []
    const anchoringChangedIds: DashPanelDefinition["id"][] = []
    let membershipChanged = false
    let eligibilityChanged = globalChanged
    let anythingChanged = globalChanged
    for (const [id, definition] of next) {
      const before = previous.get(id)
      if (!before) {
        membershipChanged = true
        anythingChanged = true
        continue
      }
      if (definition.edge !== before.edge) edgeChangedIds.push(id)
      if (definition.anchoring !== before.anchoring) {
        anchoringChangedIds.push(id)
      }
      if (
        !floatingGeometriesEqual(
          definition.floatingGeometry,
          before.floatingGeometry,
        )
      ) {
        geometryChangedIds.push(id)
      }
      if (
        definition.enabled !== before.enabled ||
        !monitorTargetsEqual(
          definition.monitorTarget,
          before.monitorTarget,
        )
      ) {
        membershipChanged = true
      }
      if (
        panelFluidGlassEligible(definition, globalFluidGlassEnabled) !==
          panelFluidGlassEligible(before, this.globalFluidGlassEnabled)
      ) {
        eligibilityChanged = true
      }
      if (
        definition.displayName !== before.displayName ||
        definition.enabled !== before.enabled ||
        definition.anchoring !== before.anchoring ||
        definition.fluidGlassEnabled !== before.fluidGlassEnabled ||
        definition.edge !== before.edge ||
        !monitorTargetsEqual(
          definition.monitorTarget,
          before.monitorTarget,
        ) ||
        !floatingGeometriesEqual(
          definition.floatingGeometry,
          before.floatingGeometry,
        )
      ) {
        anythingChanged = true
      }
    }
    for (const id of previous.keys()) {
      if (!next.has(id)) {
        membershipChanged = true
        anythingChanged = true
      }
    }
    if (!anythingChanged) return

    this.panelDefinitions = Object.freeze(
      definitions.map((definition) => Object.freeze({ ...definition })),
    )
    this.globalFluidGlassEnabled = globalFluidGlassEnabled
    for (const entry of this.entries.values()) {
      const definition = next.get(entry.panel.id)
      if (definition) entry.panel = definition
    }
    for (const id of edgeChangedIds) {
      if (this.running && next.get(id)?.enabled) {
        await this.recreateSurfacesFor(id)
      }
    }
    // Membership covers added and removed definitions too: reconcile
    // retires entries whose definition is gone and creates the new ones.
    if (this.running && membershipChanged) this.reconcile()
    let emitImmediately = false
    const anchoringConnectors = new Set<string>()
    for (const entry of this.entries.values()) {
      if (anchoringChangedIds.includes(entry.panel.id)) {
        anchoringConnectors.add(entry.connector)
      }
    }
    for (const connector of anchoringConnectors) {
      const reported = this.attachments.get(connector)
      emitImmediately = this.setMonitorAttachment(
        connector,
        reported?.attachment ?? "floating",
      ) || emitImmediately
    }
    for (const entry of this.entries.values()) {
      if (
        !geometryChangedIds.includes(entry.panel.id) ||
        edgeChangedIds.includes(entry.panel.id)
      ) {
        continue
      }
      const resolutions = this.geometryResolutionsForMonitor(
        entry.monitor,
        entry.panel,
      )
      entry.floatingResolution = resolutions.floating
      entry.attachedResolution = resolutions.attached
      if (entry.attachment !== "floating") continue
      const result = this.transitionEntryToGeometry(
        entry,
        resolutions.floating.geometry,
      )
      emitImmediately = result === "immediate" || emitImmediately
    }
    if (this.running && (emitImmediately || eligibilityChanged)) {
      await this.emitTargets()
    }
  }

  /**
   * Applies the per-output liveness verdicts to every entry at once.
   *
   * Level-triggered: an entry's glass class follows whether its output's
   * liveness row reports drawing, so a republish that never changes the
   * plugin's verdict never touches the panel. Uses the same deferred-idle
   * revision discipline as setTargetGlassReady so a stale update cannot land
   * on top of a newer one.
   */
  setOutputsDrawing(
    drawingOutputs: readonly string[],
    revision: number,
  ): void {
    const drawing = new Set(drawingOutputs)
    for (const entry of this.entries.values()) {
      // Eligibility shapes the desired value, not the writer: an ineligible
      // panel's desired state is neutral even while its output still draws
      // glass for others, and a fail-closed write must never be vetoed.
      this.setTargetGlassReady(
        entry.identity.targetId,
        drawing.has(entry.connector) &&
          this.entryFluidGlassEligible(entry),
        revision,
      )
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
        current.lifetime === expected.lifetime &&
        this.latestPresentationRevision === expected.revision &&
        // Turning glass ON requires eligibility at land time; turning it
        // OFF never does — a disabled panel must always be able to drop to
        // neutral, which is exactly what a veto here once prevented.
        (!ready || this.entryFluidGlassEligible(current))
      ) {
        current.glassReady = ready
        current.surface?.setGlassReady(ready)
      }
      return GLib.SOURCE_REMOVE
    })
    if (sourceId === 0) {
      entry.glassReady = false
      entry.surface?.setGlassReady(false)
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

    // Every definition owns its own monitor set. Removals across all
    // definitions retire together in one emission, and only then do the
    // additions run — the same two-phase shape the single panel used.
    const removed: SurfaceEntry[] = []
    const additions: Array<Readonly<{
      definition: DashPanelDefinition
      monitor: Gdk.Monitor
      orderIndex: number
    }>> = []
    this.targetResolutions.clear()
    for (const definition of this.panelDefinitions) {
      const resolution = resolveMonitorTarget(
        definition.monitorTarget,
        candidates,
      )
      this.targetResolutions.set(definition.id, resolution)
      const current = definition.enabled ? resolution.eligible : []
      const owned = [...this.entries.values()].filter(
        ({ panel }) => panel.id === definition.id,
      )
      const changes = reconcileMonitorOwnership(
        new Set(owned.map(({ monitor }) => monitor)),
        current,
      )
      const identityChanges = owned
        .filter((entry) => {
          const connector = this.monitorConnector(entry.monitor)
          return current.includes(entry.monitor) &&
            connector !== null &&
            connector !== entry.connector
        })
        .map(({ monitor }) => monitor)
      for (const monitor of new Set([
        ...changes.removed,
        ...identityChanges,
      ])) {
        const entry = this.entryFor(definition.id, monitor)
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
      for (const monitor of changes.added) {
        additions.push(Object.freeze({
          definition,
          monitor,
          orderIndex: current.indexOf(monitor),
        }))
      }
    }

    // A definition that left the collection is in no ownership diff above —
    // its entries are orphans and retire here, through the same two-phase
    // removal as a lost monitor.
    const liveDefinitionIds = new Set(
      this.panelDefinitions.map(({ id }) => id),
    )
    for (const entry of [...this.entries.values()]) {
      if (liveDefinitionIds.has(entry.panel.id)) continue
      entry.visibilityCoordinator?.cancel()
      entry.glassReady = false
      entry.surface?.setGlassReady(false)
      if (entry.geometrySignal !== 0) {
        entry.monitor.disconnect(entry.geometrySignal)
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

    let addedSurface = false

    for (const { definition, monitor, orderIndex } of additions) {
      // Output ids disambiguate monitors within one definition; the same
      // monitor carries the same output id for every panel on it.
      const allocatedIds = new Set(
        [...this.entries.values()]
          .filter(({ panel }) => panel.id === definition.id)
          .map(({ outputId }) => outputId),
      )
      const baseId = normalizeOutputId(monitor.get_connector(), orderIndex)
      const outputId = this.allocateOutputId(baseId, allocatedIds)
      const identity = createDashPanelTargetIdentity(
        definition.id,
        outputId,
      )
      const lifetime = ++this.nextLifetime
      const connector = this.monitorConnector(monitor) ?? outputId
      const attachmentStatus = this.attachments.get(connector)
      const workspaceState =
        attachmentStatus?.workspaceState ?? "normal"
      const attachment: BarAttachment = definition.anchoring
        ? attachmentStatus?.attachment ?? "floating"
        : "floating"
      const resolutions = this.geometryResolutionsForMonitor(
        monitor,
        definition,
      )
      const geometry = attachment === "attached"
        ? resolutions.attached.geometry
        : resolutions.floating.geometry
      const workspace = this.workspaceForConnector(connector)
      const hidden = workspaceState === "fullscreen"
      const surface = hidden
        ? null
        : BarSurface({
            application: this.application,
            monitor,
            namespace: identity.namespace,
            surfaceId: identity.surfaceId,
            edge: definition.edge,
            geometry,
            workspace,
            clock: this.clock,
            motion: this.motion,
          })
      const entry: SurfaceEntry = {
        identity,
        panel: definition,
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
        visibilityState: hidden ? "hidden" : "visible",
        visibilityRevision: 0,
        visibilityInput: hidden ? "absent" : "active",
        visibilityRetention: hidden ? "released" : "live",
        hiddenRetentionSource: 0,
        visibilityCoordinator: null,
      }
      entry.visibilityCoordinator =
        new LatestVisibilityCoordinator<MonitorWorkspaceState>(
          (state, revision) =>
            this.reconcileVisibility(entry, state, revision),
          (revision) => {
            entry.visibilityRevision = revision
          },
        )
      this.entries.set(identity.instanceId, entry)
      this.connectGeometrySignal(entry)
      addedSurface = true
    }
    if (addedSurface) void this.emitTargets()
  }

  private async recreateSurfacesFor(
    definitionId: DashPanelDefinition["id"],
  ): Promise<void> {
    const entries = [...this.entries.values()].filter(
      ({ panel }) => panel.id === definitionId,
    )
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
      const resolutions = this.geometryResolutionsForMonitor(
        entry.monitor,
        entry.panel,
      )
      entry.floatingResolution = resolutions.floating
      entry.attachedResolution = resolutions.attached
      entry.geometry = entry.attachment === "attached"
        ? resolutions.attached.geometry
        : resolutions.floating.geometry
      entry.lifetime = ++this.nextLifetime
      // A panel that was hidden — settled or mid-grace — stays hidden across
      // an edge change; recreating a surface just to park it off the output
      // would waste a mapped overlay.
      if (entry.visibilityState !== "visible") {
        entry.visibilityState = "hidden"
        entry.visibilityInput = "absent"
        entry.surface = null
      } else {
        entry.surface = BarSurface({
          application: this.application,
          monitor: entry.monitor,
          namespace: entry.identity.namespace,
          surfaceId: entry.identity.surfaceId,
          edge: entry.panel.edge,
          geometry: entry.geometry,
          workspace: entry.workspace,
          clock: this.clock,
          motion: this.motion,
        })
      }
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
        const resolutions = this.geometryResolutionsForMonitor(entry.monitor, entry.panel)
        current.floatingResolution = resolutions.floating
        current.attachedResolution = resolutions.attached
        const nextGeometry = current.attachment === "attached"
          ? resolutions.attached.geometry
          : resolutions.floating.geometry
        if (barGeometryEquals(current.geometry, nextGeometry)) return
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

  private entryFor(
    definitionId: string,
    monitor: Gdk.Monitor,
  ): SurfaceEntry | null {
    return [...this.entries.values()].find(
      (entry) =>
        entry.panel.id === definitionId && entry.monitor === monitor,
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
    const update = Object.freeze({ targets: this.glassTargets })
    await Promise.allSettled(
      [...this.targetListeners].map((listener) =>
        Promise.resolve(listener(update)),
      ),
    )
  }

  private geometryResolutionsForMonitor(
    monitor: Gdk.Monitor,
    definition: DashPanelDefinition,
  ): Readonly<{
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
        definition.edge,
        size,
        definition.floatingGeometry,
      ),
      attached: resolveBarGeometry(
        "attached",
        definition.edge,
        size,
        definition.floatingGeometry,
      ),
    })
  }

  private async reconcileVisibility(
    entry: SurfaceEntry,
    workspaceState: MonitorWorkspaceState,
    revision: number,
  ): Promise<void> {
    if (workspaceState === "fullscreen") {
      await this.beginHide(entry, revision)
      return
    }
    // The reason keeps reporting the compositor's reality even when the
    // panel declines it: floating with `active-workspace-maximized` is
    // exactly what anchoring-off looks like from `hgs status`.
    const attachment: BarAttachment =
      workspaceState === "maximized" && entry.panel.anchoring
        ? "attached"
        : "floating"
    entry.attachment = attachment
    entry.attachmentReason = workspaceState === "maximized"
      ? "active-workspace-maximized"
      : "active-workspace-not-maximized"
    const geometry = attachment === "attached"
      ? entry.attachedResolution.geometry
      : entry.floatingResolution.geometry
    if (!geometry) {
      entry.visibilityState = "hidden"
      this.releaseHiddenSurface(entry)
      entry.visibilityInput = "absent"
      await this.emitTargets()
      return
    }
    if (entry.visibilityState !== "visible" || !entry.surface) {
      await this.beginReveal(entry, geometry)
      return
    }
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
      entry.visibilityState = "hidden"
      entry.visibilityInput = "absent"
      entry.visibilityRetention = "released"
      return
    }
    if (entry.visibilityState === "hidden-grace") return
    // The compositor animates the exit: dropping the exclusive zone and
    // pushing the anchored margin negative slides the layer surface off the
    // output, and the glass follows the live box the whole way — the same
    // surface leaves, nothing is re-described mid-flight. The target stays
    // published while the surface exists; it retires with the surface when
    // the grace period ends, and direct scanout resumes.
    entry.visibilityState = "hidden-grace"
    entry.visibilityInput = "empty"
    entry.visibilityRetention = "grace"
    surface.setHidden(true)
    this.cancelHiddenRetention(entry)
    entry.hiddenRetentionSource = GLib.timeout_add(
      GLib.PRIORITY_DEFAULT,
      DASH_PANEL_HIDDEN_RETENTION_MS,
      () => {
        entry.hiddenRetentionSource = 0
        if (
          this.entries.get(entry.identity.instanceId) === entry &&
          entry.visibilityRevision === revision &&
          entry.visibilityState === "hidden-grace"
        ) {
          entry.visibilityState = "hidden"
          this.releaseHiddenSurface(entry)
          void this.emitTargets()
        }
        return GLib.SOURCE_REMOVE
      },
    )
    if (entry.hiddenRetentionSource === 0) {
      entry.visibilityState = "hidden"
      this.releaseHiddenSurface(entry)
      await this.emitTargets()
    }
  }

  private async beginReveal(
    entry: SurfaceEntry,
    geometry: BarGeometry,
  ): Promise<void> {
    this.cancelHiddenRetention(entry)
    entry.visibilityRetention = "live"
    if (entry.surface) {
      // Reveal from grace: the surface is still mapped just off the output,
      // so restoring the margin is the whole reveal. The compositor animates
      // the slide back and the glass never stopped drawing, so there is
      // nothing to republish and nothing to re-prove.
      entry.visibilityState = "visible"
      entry.visibilityInput = "active"
      const geometryChanged = !barGeometryEquals(entry.geometry, geometry)
      if (geometryChanged) {
        this.transitionEntryToGeometry(entry, geometry)
      }
      entry.surface.setHidden(false)
      if (geometryChanged) await this.emitTargets()
      return
    }
    // Deep reveal: the grace period has passed, so a fresh surface is created
    // at its final position and Hyprland plays its layer-open animation. The
    // new surface starts on the neutral material until its output's liveness
    // row confirms glass again.
    if (entry.geometrySignal !== 0) {
      entry.monitor.disconnect(entry.geometrySignal)
      entry.geometrySignal = 0
    }
    entry.lifetime = ++this.nextLifetime
    entry.geometry = geometry
    entry.glassReady = false
    entry.surface = BarSurface({
      application: this.application,
      monitor: entry.monitor,
      namespace: entry.identity.namespace,
      surfaceId: entry.identity.surfaceId,
      edge: entry.panel.edge,
      geometry,
      workspace: entry.workspace,
      clock: this.clock,
      motion: this.motion,
    })
    // The geometry signal captures the lifetime, so the new lifetime needs a
    // fresh connection or monitor geometry changes go unseen from now on.
    this.connectGeometrySignal(entry)
    entry.visibilityState = "visible"
    entry.visibilityInput = "active"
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
    if (entry.visibilityState === "hidden") {
      entry.visibilityInput = "absent"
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
  ): "unchanged" | "immediate" {
    if (barGeometryEquals(entry.geometry, geometry)) return "unchanged"
    // Changing the panel's geometry moves its layer surface, and Hyprland
    // animates that move itself; the plugin reads the live animated box each
    // frame, so the glass follows without being told. The output's liveness
    // verdict holds through the move, so readiness is never touched here.
    entry.geometry = geometry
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
      // Anchoring off pins this panel to its floating placement while the
      // reported attachment still reaches panels on the same output that
      // do anchor.
      const desired: BarAttachment = entry.panel.anchoring
        ? attachment
        : "floating"
      if (entry.attachment === desired) continue
      entry.attachment = desired
      const geometry = desired === "attached"
        ? entry.attachedResolution.geometry
        : entry.floatingResolution.geometry
      const result = this.transitionEntryToGeometry(entry, geometry)
      emitImmediately = result === "immediate" || emitImmediately
    }
    return emitImmediately
  }

}
