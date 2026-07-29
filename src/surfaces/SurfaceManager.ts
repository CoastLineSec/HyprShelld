import Gdk from "gi://Gdk?version=4.0"
import Gio from "gi://Gio?version=2.0"
import GLib from "gi://GLib?version=2.0"
import Gtk from "gi://Gtk?version=4.0"

import { BarSurface, type BarSurfaceHandle } from "../bar/BarSurface.tsx"
import {
  barGeometryEquals,
  barGeometryFor,
  barReservedHeight,
  type BarAttachment,
  type BarGeometry,
} from "../bar/geometry.ts"
import type {
  BarClockView,
  BarStatus,
  BarWorkspaceView,
} from "../bar/types.ts"
import { UNAVAILABLE_WORKSPACE, workspaceView } from "../bar/workspaceItem.ts"
import { UNAVAILABLE_CLOCK } from "../services/time/ClockService.ts"
import type { DashPanelDefinition } from "../dash/types.ts"
import {
  monitorTargetsEqual,
  resolveMonitorTarget,
  type MonitorTargetResolution,
} from "../dash/monitorTarget.ts"
import type { FluidGlassLayerTarget } from "../services/fluidglass/types.ts"
import type { HyprlandStatus } from "../services/hyprland/types.ts"
import type { MonitorAttachmentReason } from "../services/hyprland/monitorAttachment.ts"
import { reconcileMonitorOwnership } from "./monitorOwnership.ts"
import { normalizeOutputId } from "./outputId.ts"
import { presentationAppliesToCurrentSurface } from "./presentation.ts"
import {
  barGlassTarget,
  createDashPanelTargetIdentity,
  type DashPanelTargetIdentity,
} from "./targetIdentity.ts"

interface SurfaceEntry {
  identity: DashPanelTargetIdentity
  panel: DashPanelDefinition
  monitor: Gdk.Monitor
  outputId: string
  connector: string
  surface: BarSurfaceHandle
  geometry: BarGeometry | null
  attachment: BarAttachment
  attachmentReason: MonitorAttachmentReason
  workspace: BarWorkspaceView
  glassReady: boolean
  lifetime: number
  geometrySignal: number
}

export type SurfaceTargetListener = (
  targets: readonly FluidGlassLayerTarget[],
) => void | Promise<void>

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
  private targetResolution: MonitorTargetResolution<Gdk.Monitor>
  private workspaces = new Map<string, HyprlandStatus["workspaces"][number]>()
  private attachments = new Map<
    string,
    HyprlandStatus["attachments"][number]
  >()

  constructor(
    private readonly application: Gtk.Application,
    display: Gdk.Display,
    private panelDefinition: DashPanelDefinition,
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
          workspace: entry.workspace,
          attachment: entry.attachment,
          attachmentReason: entry.attachmentReason,
          geometry: entry.geometry && target
            ? Object.freeze({
                margins: entry.geometry.margins,
                barHeight: entry.geometry.rect.height,
                reservedHeight: barReservedHeight(entry.geometry),
                materialRect: entry.geometry.rect,
                cornerRadii: entry.geometry.corners,
                fluidGlassShape: target.shape.kind,
              })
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
          monitorTarget: Object.freeze({
            mode: this.panelDefinition.monitorTarget.mode,
            configuredConnectors:
              this.targetResolution.configuredConnectors,
            resolvedConnectors: this.targetResolution.resolvedConnectors,
            unresolvedConnectors:
              this.targetResolution.unresolvedConnectors,
          }),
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
        return entry.geometry
          ? [barGlassTarget(entry.identity, entry.geometry)]
          : []
      }),
    )
  }

  subscribeTargets(listener: SurfaceTargetListener): () => void {
    this.targetListeners.add(listener)
    listener(this.glassTargets)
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

  setPanelDefinition(definition: DashPanelDefinition): void {
    if (definition.id !== this.panelDefinition.id) {
      throw new Error("The primary Dash Panel identity cannot change")
    }
    const targetChanged = !monitorTargetsEqual(
      definition.monitorTarget,
      this.panelDefinition.monitorTarget,
    )
    const enabledChanged =
      definition.enabled !== this.panelDefinition.enabled
    if (
      definition.displayName === this.panelDefinition.displayName &&
      !enabledChanged &&
      !targetChanged
    ) {
      return
    }

    this.panelDefinition = Object.freeze({ ...definition })
    for (const entry of this.entries.values()) {
      entry.panel = this.panelDefinition
    }
    if (this.running && (enabledChanged || targetChanged)) this.reconcile()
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
      const geometry = this.geometryForMonitor(monitor, attachment)
      const workspace = this.workspaceForConnector(connector)
      const surface = BarSurface({
        application: this.application,
        monitor,
        namespace: identity.namespace,
        surfaceId: identity.surfaceId,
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
        geometrySignal: 0,
      }
      entry.geometrySignal = monitor.connect("notify::geometry", () => {
        const currentEntry = this.entries.get(identity.instanceId)
        if (
          currentEntry !== entry ||
          currentEntry.lifetime !== lifetime
        ) {
          return
        }
        const nextGeometry = this.geometryForMonitor(
          monitor,
          currentEntry.attachment,
        )
        if (barGeometryEquals(currentEntry.geometry, nextGeometry)) return
        currentEntry.glassReady = false
        currentEntry.surface.setGlassReady(false)
        currentEntry.geometry = nextGeometry
        currentEntry.surface.setGeometry(nextGeometry)
        void this.emitTargets()
      })
      this.entries.set(identity.instanceId, entry)
      addedSurface = true
    }
    if (addedSurface) void this.emitTargets()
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
    await Promise.allSettled(
      [...this.targetListeners].map((listener) =>
        Promise.resolve(listener(targets)),
      ),
    )
  }

  private geometryForMonitor(
    monitor: Gdk.Monitor,
    attachment: BarAttachment,
  ): BarGeometry | null {
    return barGeometryFor(attachment, monitor.get_geometry().width)
  }

  /**
   * Applies a new attachment state to one monitor.
   *
   * The surface and the glass target are updated from the same resolved
   * geometry, so the widget and the compositor material cannot describe
   * different rectangles.
   */
  setMonitorAttachment(connector: string, attachment: BarAttachment): boolean {
    let changed = false
    for (const entry of this.entries.values()) {
      if (entry.connector !== connector) continue
      if (entry.attachment === attachment) continue
      const geometry = this.geometryForMonitor(entry.monitor, attachment)
      entry.glassReady = false
      entry.surface.setGlassReady(false)
      entry.attachment = attachment
      entry.geometry = geometry
      entry.surface.setGeometry(geometry)
      changed = true
    }
    return changed
  }

}
