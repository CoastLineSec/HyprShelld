import Pango from "gi://Pango?version=1.0"
import Gtk4LayerShell from "gi://Gtk4LayerShell?version=1.0"
import Cairo from "cairo"
import { Astal, Gdk, Gtk } from "ags/gtk4"

import {
  BAR_CONTENT_HEIGHT,
  barReservedHeight,
  type BarGeometry,
} from "./geometry.ts"
import { workspaceCharacterLimit } from "./layout.ts"
import {
  barTransitionFrame,
  morphMatchesDestination,
} from "./transition.ts"
import type {
  BarClockView,
  BarTransitionStatus,
  BarWorkspaceView,
} from "./types.ts"
import type { FluidGlassPresentationMorph } from "../services/fluidglass/types.ts"

interface BarSurfaceProps {
  application: Gtk.Application
  monitor: Gdk.Monitor
  namespace: string
  surfaceId: string
  geometry: BarGeometry | null
  workspace: BarWorkspaceView
  clock: BarClockView
}

export interface BarSurfaceHandle {
  readonly window: Astal.Window
  animationsEnabled(): boolean
  transitionStatus(): BarTransitionStatus
  prepareMorph(geometry: BarGeometry): Promise<void>
  startMorph(
    morph: FluidGlassPresentationMorph,
    geometry: BarGeometry,
  ): boolean
  setGlassReady(ready: boolean): void
  setGeometry(geometry: BarGeometry | null): void
  setWorkspace(workspace: BarWorkspaceView): void
  setClock(clock: BarClockView): void
  destroy(): void
}

export function BarSurface({
  application,
  monitor,
  namespace,
  surfaceId,
  geometry,
  workspace,
  clock,
}: BarSurfaceProps): BarSurfaceHandle {
  const { LEFT, RIGHT, TOP } = Astal.WindowAnchor
  let layerWindow: Astal.Window | null = null
  let envelope: Gtk.Widget | null = null
  let content: Gtk.Widget | null = null
  let workspaceLabel: Gtk.Label | null = null
  let clockLabel: Gtk.Label | null = null
  let destroyed = false
  let tickCallback = 0
  let realizeSignal = 0
  let radiusProvider: Gtk.CssProvider | null = null
  let appliedRadius: number | null = null
  let transitionRevision = 0
  const prepareWaiters = new Set<() => void>()
  let currentRect = geometry?.rect ?? null
  let currentRadius = geometry?.corners.topLeft ?? 0
  let destinationGeometry = geometry
  let transitionState: BarTransitionStatus["state"] = "settled"
  let activeMorph: FluidGlassPresentationMorph | null = null
  let exclusiveZone = geometry ? barReservedHeight(geometry) : 0

  const removeTickCallback = (): void => {
    transitionRevision += 1
    if (tickCallback !== 0 && content) {
      content.remove_tick_callback(tickCallback)
    }
    tickCallback = 0
  }

  const setInputRegion = (
    rect: Readonly<{ x: number; y: number; width: number; height: number }> | null,
  ): void => {
    const surface = layerWindow?.get_surface()
    if (!surface) return
    const region = new Cairo.Region()
    if (rect) {
      region.unionRectangle({
        x: Math.round(rect.x),
        y: Math.round(rect.y),
        width: Math.max(1, Math.round(rect.width)),
        height: Math.max(1, Math.round(rect.height)),
      })
    }
    surface.set_input_region(region)
  }

  const applyVisualGeometry = (
    rect: Readonly<{ x: number; y: number; width: number; height: number }>,
    radius: number,
    envelopeHeight: number,
  ): void => {
    if (destroyed || !content || !envelope) return
    content.visible = true
    const monitorWidth = monitor.get_geometry().width
    content.marginTop = rect.y
    content.marginBottom = Math.max(
      0,
      envelopeHeight - rect.y - rect.height,
    )
    content.marginStart = rect.x
    content.marginEnd = Math.max(0, monitorWidth - rect.x - rect.width)
    content.heightRequest = rect.height
    envelope.heightRequest = envelopeHeight
    if (radius !== appliedRadius) {
      if (!radiusProvider) {
        radiusProvider = new Gtk.CssProvider()
        content.get_style_context().add_provider(
          radiusProvider,
          Gtk.STYLE_PROVIDER_PRIORITY_USER,
        )
      }
      radiusProvider.load_from_string(
        `.hgs-bar-surface { border-radius: ${radius}px; }`,
      )
      appliedRadius = radius
    }
    if (workspaceLabel) {
      workspaceLabel.maxWidthChars = workspaceCharacterLimit(rect.width)
    }
    currentRect = Object.freeze({ ...rect })
    currentRadius = radius
    setInputRegion(rect)
    content.queue_resize()
  }

  const applyWorkspace = (value: BarWorkspaceView): void => {
    if (destroyed || !workspaceLabel) return
    workspaceLabel.label = value.text
    if (value.available) {
      workspaceLabel.remove_css_class("hgs-bar-unavailable")
    } else {
      workspaceLabel.add_css_class("hgs-bar-unavailable")
    }
  }
  const applyClock = (value: BarClockView): void => {
    if (destroyed || !clockLabel) return
    clockLabel.label = value.text
    if (value.available) {
      clockLabel.remove_css_class("hgs-bar-unavailable")
    } else {
      clockLabel.add_css_class("hgs-bar-unavailable")
    }
  }

  /**
   * Applies one resolved geometry to the surface.
   *
   * Margins come from the geometry rather than the stylesheet so the widget
   * and the Fluid Glass target always describe the same rectangle. The CSS
   * class carries only the corner treatment, which cannot be expressed as a
   * widget property.
   */
  const applyGeometry = (value: BarGeometry | null): void => {
    if (destroyed || !content || !envelope) return
    removeTickCallback()
    transitionState = "settled"
    activeMorph = null
    destinationGeometry = value
    if (!value) {
      content.visible = false
      envelope.heightRequest = 0
      currentRect = null
      currentRadius = 0
      setInputRegion(null)
      if (layerWindow) Gtk4LayerShell.set_exclusive_zone(layerWindow, 0)
      exclusiveZone = 0
      return
    }
    const rect = value?.rect ?? {
      x: 0,
      y: 0,
      width: monitor.get_geometry().width,
      height: BAR_CONTENT_HEIGHT,
    }
    const radius = value?.corners.topLeft ?? 0
    applyVisualGeometry(
      rect,
      radius,
      value ? barReservedHeight(value) : BAR_CONTENT_HEIGHT,
    )
    if (layerWindow) {
      Gtk4LayerShell.set_exclusive_zone(
        layerWindow,
        value ? barReservedHeight(value) : 0,
      )
      exclusiveZone = value ? barReservedHeight(value) : 0
    }
  }

  const window = (
    <window
      name={`bar-${surfaceId}`}
      application={application}
      namespace={namespace}
      class="hgs-bar-window"
      visible
      gdkmonitor={monitor}
      anchor={TOP | LEFT | RIGHT}
      exclusivity={Astal.Exclusivity.EXCLUSIVE}
      keymode={Astal.Keymode.NONE}
      layer={Astal.Layer.TOP}
    >
      <box
        orientation={Gtk.Orientation.VERTICAL}
        $={(widget) => {
          envelope = widget
          applyGeometry(geometry)
        }}
      >
        <centerbox
          cssName="centerbox"
          class="hgs-bar-surface"
          shrinkCenterLast
          $={(widget) => {
            content = widget
            applyGeometry(geometry)
          }}
        >
          <box
            $type="start"
            class="hgs-bar-region hgs-bar-region-start"
            hexpand
          >
            <label
              class="hgs-bar-workspace"
              label={workspace.text}
              ellipsize={Pango.EllipsizeMode.END}
              maxWidthChars={workspaceCharacterLimit(geometry?.rect.width ?? 0)}
              singleLineMode
              xalign={0}
              $={(label) => {
                workspaceLabel = label
                applyWorkspace(workspace)
              }}
            />
          </box>
          <box $type="center" class="hgs-bar-region hgs-bar-region-center">
            <label
              class="hgs-bar-clock"
              label={clock.text}
              ellipsize={Pango.EllipsizeMode.END}
              maxWidthChars={32}
              singleLineMode
              xalign={0.5}
              $={(label) => {
                clockLabel = label
                applyClock(clock)
              }}
            />
          </box>
          <box
            $type="end"
            class="hgs-bar-region hgs-bar-region-end"
            hexpand
            halign={Gtk.Align.END}
          />
        </centerbox>
      </box>
    </window>
  ) as Astal.Window
  layerWindow = window
  realizeSignal = window.connect("realize", () => {
    setInputRegion(currentRect)
  })
  applyGeometry(geometry)

  return {
    window,
    animationsEnabled(): boolean {
      return Gtk.Settings.get_default()?.gtk_enable_animations !== false
    },
    transitionStatus(): BarTransitionStatus {
      return Object.freeze({
        state: transitionState,
        transitionId: activeMorph?.transitionId ?? null,
        source: activeMorph?.source ?? null,
        current: currentRect
          ? Object.freeze({ rect: currentRect, radius: currentRadius })
          : null,
        destination: activeMorph?.destination ?? (
          destinationGeometry
            ? Object.freeze({
                rect: destinationGeometry.rect,
                radius: destinationGeometry.corners.topLeft,
              })
            : null
        ),
        durationMs: activeMorph?.durationMs ?? null,
        envelopeHeight: envelope?.heightRequest ?? 0,
        exclusiveZone,
        reducedMotion:
          Gtk.Settings.get_default()?.gtk_enable_animations === false,
      })
    },
    prepareMorph(value: BarGeometry): Promise<void> {
      if (destroyed || !content || !envelope) return Promise.resolve()
      const previousDestination = destinationGeometry
      destinationGeometry = value
      transitionState = "preparing"
      const transitionEnvelopeHeight = Math.max(
        previousDestination ? barReservedHeight(previousDestination) : 0,
        barReservedHeight(value),
      )
      envelope.heightRequest = transitionEnvelopeHeight
      Gtk4LayerShell.set_exclusive_zone(
        window,
        barReservedHeight(value),
      )
      exclusiveZone = barReservedHeight(value)
      if (currentRect) {
        applyVisualGeometry(
          currentRect,
          currentRadius,
          transitionEnvelopeHeight,
        )
      }
      return new Promise((resolve) => {
        const finish = (): void => {
          if (!prepareWaiters.delete(finish)) return
          resolve()
        }
        prepareWaiters.add(finish)
        content!.add_tick_callback(() => {
          finish()
          return false
        })
      })
    },
    startMorph(
      morph: FluidGlassPresentationMorph,
      value: BarGeometry,
    ): boolean {
      const destination = {
        rect: value.rect,
        radius: value.corners.topLeft,
      }
      if (
        destroyed ||
        !content ||
        !envelope ||
        morph.state !== "active" ||
        !morphMatchesDestination(morph, destination)
      ) {
        applyGeometry(value)
        return false
      }
      removeTickCallback()
      destinationGeometry = value
      transitionState = "active"
      activeMorph = morph
      const transitionEnvelopeHeight = Math.max(
        envelope.heightRequest,
        Math.ceil(morph.source.rect.y + morph.source.rect.height),
        Math.ceil(morph.destination.rect.y + morph.destination.rect.height),
      )
      envelope.heightRequest = transitionEnvelopeHeight
      const revision = transitionRevision
      tickCallback = content.add_tick_callback((_widget, frameClock) => {
        if (
          destroyed ||
          !content ||
          revision !== transitionRevision
        ) {
          tickCallback = 0
          return false
        }
        const frame = barTransitionFrame(
          morph,
          frameClock.get_frame_time() / 1_000,
        )
        applyVisualGeometry(
          frame.rect,
          frame.radius,
          transitionEnvelopeHeight,
        )
        if (!frame.complete) return true
        tickCallback = 0
        applyGeometry(value)
        return false
      })
      return true
    },
    setGlassReady(ready: boolean): void {
      if (destroyed || !content) return
      if (ready) {
        content.add_css_class("hgs-bar-glass")
      } else {
        content.remove_css_class("hgs-bar-glass")
        if (destinationGeometry) applyGeometry(destinationGeometry)
      }
    },
    setGeometry(value: BarGeometry | null): void {
      applyGeometry(value)
    },
    setWorkspace(value: BarWorkspaceView): void {
      applyWorkspace(value)
    },
    setClock(value: BarClockView): void {
      applyClock(value)
    },
    destroy(): void {
      if (destroyed) return
      destroyed = true
      removeTickCallback()
      for (const finish of prepareWaiters) finish()
      if (realizeSignal !== 0) {
        window.disconnect(realizeSignal)
        realizeSignal = 0
      }
      content?.remove_css_class("hgs-bar-glass")
      if (content && radiusProvider) {
        content.get_style_context().remove_provider(radiusProvider)
      }
      radiusProvider = null
      window.destroy()
      content = null
      envelope = null
      layerWindow = null
      workspaceLabel = null
      clockLabel = null
    },
  }
}
