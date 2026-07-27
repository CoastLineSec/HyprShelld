import Gdk from "gi://Gdk?version=4.0"
import Gio from "gi://Gio?version=2.0"
import GLib from "gi://GLib?version=2.0"
import Gtk from "gi://Gtk?version=4.0"

import {
  FoundationSurface,
  FOUNDATION_SURFACE_METRICS,
  type FoundationSurfaceGeometry,
  type FoundationSurfaceHandle,
} from "./FoundationSurface"
import { normalizeOutputId } from "./outputId"
import { presentationAppliesToCurrentSurface } from "./presentation.ts"
import {
  createFoundationTargetIdentity,
  foundationGlassTarget,
  type FoundationTargetIdentity,
} from "./targetIdentity.ts"
import type { FluidGlassLayerTarget } from "../services/fluidglass/types.ts"

interface SurfaceEntry {
  identity: FoundationTargetIdentity
  outputId: string
  surface: FoundationSurfaceHandle
  geometry: FoundationSurfaceGeometry | null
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

  constructor(
    private readonly application: Gtk.Application,
    display: Gdk.Display,
  ) {
    this.monitors = display.get_monitors() as Gio.ListModel<Gdk.Monitor>
  }

  get size(): number {
    return this.entries.size
  }

  get glassTargets(): readonly FluidGlassLayerTarget[] {
    return Object.freeze(
      [...this.entries.values()].flatMap((entry) => {
        return entry.geometry
          ? [foundationGlassTarget(entry.identity, entry.geometry)]
          : []
      }),
    )
  }

  get glassReadyCount(): number {
    return [...this.entries.values()].filter(({ surface }) =>
      surface.window.get_css_classes().includes("hgs-glass-ready"),
    ).length
  }

  subscribeTargets(listener: SurfaceTargetListener): () => void {
    this.targetListeners.add(listener)
    listener(this.glassTargets)
    return () => this.targetListeners.delete(listener)
  }

  start(): void {
    if (this.monitorSignal !== 0) {
      return
    }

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

  private reconcile(): void {
    if (!this.running) return
    if (this.removalInProgress) {
      return
    }
    const current = this.currentMonitors()
    const currentSet = new Set(current)
    const removed: SurfaceEntry[] = []

    for (const [monitor, entry] of this.entries) {
      if (!currentSet.has(monitor)) {
        entry.surface.setGlassReady(false)
        if (entry.geometrySignal !== 0) {
          monitor.disconnect(entry.geometrySignal)
        }
        this.entries.delete(monitor)
        this.retiredSurfaces.add(entry)
        removed.push(entry)
      }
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
        if (!this.running) return
        this.reconcile()
      })
      return
    }

    const allocatedIds = new Set(
      [...this.entries.values()].map(({ outputId }) => outputId),
    )
    let addedSurface = false

    current.forEach((monitor, index) => {
      if (this.entries.has(monitor)) {
        return
      }

      const baseId = normalizeOutputId(monitor.get_connector(), index)
      const outputId = this.allocateOutputId(baseId, allocatedIds)
      allocatedIds.add(outputId)
      const identity = createFoundationTargetIdentity(outputId)
      const lifetime = ++this.nextLifetime
      const surface = FoundationSurface({
        application: this.application,
        monitor,
        namespace: identity.namespace,
        outputId: monitor.get_connector() ?? outputId,
        surfaceId: outputId,
      })
      const entry: SurfaceEntry = {
        identity,
        outputId,
        geometry: this.geometryForMonitor(monitor),
        lifetime,
        surface,
        geometrySignal: 0,
      }
      entry.geometrySignal = monitor.connect("notify::geometry", () => {
        const current = this.entries.get(monitor)
        if (current !== entry || current.lifetime !== lifetime) return
        current.geometry = this.geometryForMonitor(monitor)
        this.emitTargets()
      })
      this.entries.set(monitor, entry)
      addedSurface = true
    })
    if (addedSurface) {
      void this.emitTargets()
    }
  }

  private currentMonitors(): Gdk.Monitor[] {
    const result: Gdk.Monitor[] = []

    for (let index = 0; index < this.monitors.get_n_items(); index += 1) {
      const monitor = this.monitors.get_item(index)
      if (monitor) {
        result.push(monitor)
      }
    }

    return result
  }

  private allocateOutputId(baseId: string, allocated: Set<string>): string {
    if (!allocated.has(baseId)) {
      return baseId
    }

    let suffix = 2
    while (allocated.has(`${baseId}-${suffix}`)) {
      suffix += 1
    }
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
  ): FoundationSurfaceGeometry | null {
    const monitorGeometry = monitor.get_geometry()
    const width =
      monitorGeometry.width - FOUNDATION_SURFACE_METRICS.horizontalMargin * 2
    if (width <= 0) return null
    return Object.freeze({
      x: FOUNDATION_SURFACE_METRICS.horizontalMargin,
      y: FOUNDATION_SURFACE_METRICS.verticalMargin,
      width,
      height: FOUNDATION_SURFACE_METRICS.contentHeight,
    })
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
    const lifetime = entry.lifetime
    const expected = { targetId, lifetime, revision }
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
      entry.surface.setGlassReady(false)
      entry.surface.window.remove_css_class("hgs-glass-ready")
    }
  }
}
