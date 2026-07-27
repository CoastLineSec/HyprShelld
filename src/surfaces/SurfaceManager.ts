import Gdk from "gi://Gdk?version=4.0"
import Gio from "gi://Gio?version=2.0"
import Gtk from "gi://Gtk?version=4.0"

import { FoundationSurface } from "./FoundationSurface"
import { normalizeOutputId } from "./outputId"
import {
  createFoundationTargetIdentity,
  foundationGlassTarget,
  type FoundationTargetIdentity,
} from "./targetIdentity.ts"
import type { FluidGlassLayerTarget } from "../services/fluidglass/types.ts"

interface SurfaceEntry {
  identity: FoundationTargetIdentity
  outputId: string
  window: Gtk.Window
}

export type SurfaceTargetListener = (
  targets: readonly FluidGlassLayerTarget[],
) => void

export class SurfaceManager {
  private readonly entries = new Map<Gdk.Monitor, SurfaceEntry>()
  private readonly monitors: Gio.ListModel<Gdk.Monitor>
  private readonly targetListeners = new Set<SurfaceTargetListener>()
  private monitorSignal = 0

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
      [...this.entries.values()].map(({ identity }) =>
        foundationGlassTarget(identity),
      ),
    )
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

    this.monitorSignal = this.monitors.connect("items-changed", () => {
      this.reconcile()
    })
    this.reconcile()
  }

  stop(): void {
    if (this.monitorSignal !== 0) {
      this.monitors.disconnect(this.monitorSignal)
      this.monitorSignal = 0
    }

    for (const entry of this.entries.values()) {
      entry.window.destroy()
    }
    this.entries.clear()
    this.emitTargets()
  }

  private reconcile(): void {
    const current = this.currentMonitors()
    const currentSet = new Set(current)
    let removedSurface = false

    for (const [monitor, entry] of this.entries) {
      if (!currentSet.has(monitor)) {
        entry.window.destroy()
        this.entries.delete(monitor)
        removedSurface = true
      }
    }

    // Publish removals before replacements. A compositor may replace a monitor
    // object while preserving its connector name; collapsing both changes into
    // one identical target set could transfer stale draw readiness to the new
    // layer surface.
    if (removedSurface) {
      this.emitTargets()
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

      this.entries.set(monitor, {
        identity,
        outputId,
        window: FoundationSurface({
          application: this.application,
          monitor,
          namespace: identity.namespace,
          outputId: monitor.get_connector() ?? outputId,
          surfaceId: outputId,
        }),
      })
      addedSurface = true
    })
    if (addedSurface) {
      this.emitTargets()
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

  private emitTargets(): void {
    const targets = this.glassTargets
    for (const listener of this.targetListeners) {
      listener(targets)
    }
  }
}
