import Gdk from "gi://Gdk?version=4.0"
import Gio from "gi://Gio?version=2.0"
import GLib from "gi://GLib?version=2.0"
import Gtk from "gi://Gtk?version=4.0"

import {
  BAR_SURFACE_METRICS,
  BarSurface,
  type BarSurfaceGeometry,
  type BarSurfaceHandle,
} from "../bar/BarSurface.tsx"
import type {
  BarClockView,
  BarStatus,
  BarWorkspaceView,
} from "../bar/types.ts"
import { UNAVAILABLE_WORKSPACE, workspaceView } from "../bar/workspaceItem.ts"
import { UNAVAILABLE_CLOCK } from "../services/time/ClockService.ts"
import type { FluidGlassLayerTarget } from "../services/fluidglass/types.ts"
import type { HyprlandStatus } from "../services/hyprland/types.ts"
import { reconcileMonitorOwnership } from "./monitorOwnership.ts"
import { normalizeOutputId } from "./outputId.ts"
import { presentationAppliesToCurrentSurface } from "./presentation.ts"
import {
  barGlassTarget,
  createBarTargetIdentity,
  type BarTargetIdentity,
} from "./targetIdentity.ts"

interface SurfaceEntry {
  identity: BarTargetIdentity
  outputId: string
  connector: string
  surface: BarSurfaceHandle
  geometry: BarSurfaceGeometry | null
  workspace: BarWorkspaceView
  glassReady: boolean
  lifetime: number
  geometrySignal: number
}

export type SurfaceTargetListener = (
  targets: readonly FluidGlassLayerTarget[],
) => void | Promise<void>

export class SurfaceManager {
  private readonly entries = new Map<Gdk.Monitor, SurfaceEntry>()
  private readonly monitors: Gio.ListModel<Gdk.Monitor>
  private readonly targetListeners = new Set<SurfaceTargetListener>()
  private monitorSignal = 0
  private nextLifetime = 0
  private latestPresentationRevision = 0
  private running = false
  private removalInProgress = false
  private readonly retiredSurfaces = new Set<SurfaceEntry>()
  private clock: BarClockView = UNAVAILABLE_CLOCK
  private workspaceAvailable = false
  private workspaces = new Map<string, HyprlandStatus["workspaces"][number]>()

  constructor(
    private readonly application: Gtk.Application,
    display: Gdk.Display,
  ) {
    this.monitors = display.get_monitors() as Gio.ListModel<Gdk.Monitor>
  }

  get size(): number {
    return this.entries.size
  }

  get status(): BarStatus {
    const outputs = [...this.entries.values()]
      .sort((left, right) => left.outputId.localeCompare(right.outputId))
      .map((entry) => Object.freeze({
        outputId: entry.outputId,
        namespace: entry.identity.namespace,
        targetId: entry.identity.targetId,
        presentation: entry.glassReady ? "glass" as const : "neutral" as const,
        workspace: entry.workspace,
      }))
    const glass = outputs.filter(
      ({ presentation }) => presentation === "glass",
    ).length
    return Object.freeze({
      count: outputs.length,
      glass,
      neutral: outputs.length - glass,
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

    for (const [monitor, entry] of this.entries) {
      entry.glassReady = false
      entry.surface.destroy()
      if (entry.geometrySignal !== 0) {
        monitor.disconnect(entry.geometrySignal)
      }
    }
    this.entries.clear()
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
    for (const entry of this.entries.values()) {
      const next = this.workspaceForConnector(entry.connector)
      entry.workspace = next
      entry.surface.setWorkspace(next)
    }
  }

  setClockStatus(status: BarClockView): void {
    this.clock = Object.freeze({ ...status })
    for (const entry of this.entries.values()) {
      entry.surface.setClock(this.clock)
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
        if (ready) {
          current.surface.window.add_css_class("hgs-glass-ready")
        } else {
          current.surface.window.remove_css_class("hgs-glass-ready")
        }
      }
      return GLib.SOURCE_REMOVE
    })
    if (sourceId === 0) {
      entry.glassReady = false
      entry.surface.setGlassReady(false)
      entry.surface.window.remove_css_class("hgs-glass-ready")
    }
  }

  private reconcile(): void {
    if (!this.running || this.removalInProgress) return
    const current = this.currentMonitors()
    const changes = reconcileMonitorOwnership(
      new Set(this.entries.keys()),
      current,
    )
    const removed: SurfaceEntry[] = []

    for (const monitor of changes.removed) {
      const entry = this.entries.get(monitor)
      if (!entry) continue
      entry.glassReady = false
      entry.surface.setGlassReady(false)
      if (entry.geometrySignal !== 0) {
        monitor.disconnect(entry.geometrySignal)
      }
      this.entries.delete(monitor)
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
      const identity = createBarTargetIdentity(outputId)
      const lifetime = ++this.nextLifetime
      const connector = monitor.get_connector() ?? outputId
      const geometry = this.geometryForMonitor(monitor)
      const workspace = this.workspaceForConnector(connector)
      const surface = BarSurface({
        application: this.application,
        monitor,
        namespace: identity.namespace,
        surfaceId: outputId,
        layoutWidth: geometry?.width ?? 0,
        workspace,
        clock: this.clock,
      })
      const entry: SurfaceEntry = {
        identity,
        outputId,
        connector,
        geometry,
        workspace,
        glassReady: false,
        lifetime,
        surface,
        geometrySignal: 0,
      }
      entry.geometrySignal = monitor.connect("notify::geometry", () => {
        const currentEntry = this.entries.get(monitor)
        if (
          currentEntry !== entry ||
          currentEntry.lifetime !== lifetime
        ) {
          return
        }
        currentEntry.geometry = this.geometryForMonitor(monitor)
        currentEntry.surface.setLayoutWidth(
          currentEntry.geometry?.width ?? 0,
        )
        void this.emitTargets()
      })
      this.entries.set(monitor, entry)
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
  ): BarSurfaceGeometry | null {
    const monitorGeometry = monitor.get_geometry()
    const width =
      monitorGeometry.width - BAR_SURFACE_METRICS.horizontalMargin * 2
    if (width <= 0) return null
    return Object.freeze({
      x: BAR_SURFACE_METRICS.horizontalMargin,
      y: BAR_SURFACE_METRICS.verticalMargin,
      width,
      height: BAR_SURFACE_METRICS.contentHeight,
    })
  }
}
