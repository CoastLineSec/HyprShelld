import GLib from "gi://GLib?version=2.0"
import Pango from "gi://Pango?version=1.0"
import Gtk4LayerShell from "gi://Gtk4LayerShell?version=1.0"
import Cairo from "cairo"
import { Astal, Gdk, Gtk } from "ags/gtk4"
import type { CCProps } from "gnim"
import { intrinsicElements } from "gnim/gtk4/jsx-runtime"

import {
  barRectEquals,
  barReservedExtent,
  monitorRectToSurfaceRect,
  panelOrientation,
  type BarGeometry,
  type BarMonitorGeometry,
  type BarRect,
} from "./geometry.ts"
import { workspaceCharacterLimit } from "./layout.ts"
import type {
  BarClockView,
  BarTransitionStatus,
  BarWorkspaceView,
} from "./types.ts"
import type { DashPanelEdge } from "../dash/types.ts"
import { verticalWorkspacePresentation } from "./verticalItems.ts"

Object.assign(intrinsicElements, { fixed: Gtk.Fixed })

declare global {
  namespace JSX {
    interface IntrinsicElements {
      fixed: CCProps<Gtk.Fixed, Partial<Gtk.Fixed.ConstructorProps>>
    }
  }
}

export interface BarMotionSettings {
  readonly enabled: boolean
  readonly durationMs: number
}

interface BarSurfaceProps {
  application: Gtk.Application
  monitor: Gdk.Monitor
  namespace: string
  surfaceId: string
  edge: DashPanelEdge
  geometry: BarGeometry | null
  workspace: BarWorkspaceView
  clock: BarClockView
  motion: BarMotionSettings
}

export interface BarSurfaceHandle {
  readonly window: Astal.Window
  transitionStatus(): BarTransitionStatus
  setGlassReady(ready: boolean): void
  setGeometry(geometry: BarGeometry | null): void
  setWorkspace(workspace: BarWorkspaceView): void
  setClock(clock: BarClockView): void
  /**
   * Slides the surface off or back onto its output.
   *
   * Hiding pushes the anchored-edge margin negative by the full envelope and
   * releases the exclusive zone; the compositor animates the margin change,
   * so the panel leaves as the same surface it was — glass and all — instead
   * of being re-described mid-flight. Revealing restores the margin.
   */
  setHidden(hidden: boolean): void
  /** Applies new animation settings; disabling ends a morph in place. */
  setMotion(motion: BarMotionSettings): void
  destroy(): void
}

function monitorSize(monitor: Gdk.Monitor): BarMonitorGeometry {
  const geometry = monitor.get_geometry()
  return Object.freeze({
    width: geometry.width,
    height: geometry.height,
  })
}

function primarySpan(rect: BarRect, edge: DashPanelEdge): number {
  return panelOrientation(edge) === "horizontal"
    ? rect.width
    : rect.height
}

interface VerticalWorkspaceHandle {
  readonly widget: Gtk.Box
  readonly labels: readonly Gtk.Label[]
  setWorkspace(value: BarWorkspaceView): void
}

interface VerticalClockHandle {
  readonly widget: Gtk.Box
  readonly labels: readonly Gtk.Label[]
  setClock(value: BarClockView): void
}

function updateAccessibleText(widget: Gtk.Widget, text: string): void {
  widget.tooltipText = text
  widget.update_property(
    [Gtk.AccessibleProperty.LABEL],
    [text],
  )
}

function compactLabel(
  className: string,
  maximumCharacters: number,
): Gtk.Label {
  const label = new Gtk.Label({
    accessibleRole: Gtk.AccessibleRole.NONE,
    ellipsize: Pango.EllipsizeMode.END,
    label: "",
    maxWidthChars: maximumCharacters,
    justify: Gtk.Justification.CENTER,
    singleLineMode: true,
    xalign: 0.5,
    yalign: 0.5,
  })
  label.hexpand = true
  label.halign = Gtk.Align.FILL
  label.overflow = Gtk.Overflow.HIDDEN
  label.add_css_class(className)
  return label
}

function createVerticalWorkspace(
  workspace: BarWorkspaceView,
): VerticalWorkspaceHandle {
  const widget = new Gtk.Box({
    accessibleRole: Gtk.AccessibleRole.LABEL,
    orientation: Gtk.Orientation.VERTICAL,
    spacing: 1,
  })
  const id = compactLabel("hyprshelld-bar-workspace-id", 5)
  const name = compactLabel("hyprshelld-bar-workspace-name", 4)
  const labels = Object.freeze([id, name])
  widget.add_css_class("hyprshelld-bar-workspace")
  widget.hexpand = true
  widget.halign = Gtk.Align.FILL
  widget.valign = Gtk.Align.START
  widget.overflow = Gtk.Overflow.HIDDEN
  widget.append(id)
  widget.append(name)

  const setWorkspace = (value: BarWorkspaceView): void => {
    const presentation = verticalWorkspacePresentation(value)
    id.label = presentation.id
    name.label = presentation.name
    name.visible = presentation.name.length > 0
    updateAccessibleText(widget, presentation.accessibleText)
  }
  setWorkspace(workspace)

  return Object.freeze({
    widget,
    labels,
    setWorkspace,
  })
}

function createVerticalClock(
  clock: BarClockView,
): VerticalClockHandle {
  const widget = new Gtk.Box({
    accessibleRole: Gtk.AccessibleRole.LABEL,
    orientation: Gtk.Orientation.VERTICAL,
    spacing: 0,
  })
  const weekday = compactLabel("hyprshelld-bar-clock-date", 5)
  const month = compactLabel("hyprshelld-bar-clock-date", 5)
  const day = compactLabel("hyprshelld-bar-clock-date", 5)
  const time = compactLabel("hyprshelld-bar-clock-time", 5)
  const dayPeriod = compactLabel("hyprshelld-bar-clock-period", 5)
  const labels = Object.freeze([
    weekday,
    month,
    day,
    time,
    dayPeriod,
  ])
  widget.add_css_class("hyprshelld-bar-clock")
  widget.hexpand = true
  widget.halign = Gtk.Align.FILL
  widget.valign = Gtk.Align.CENTER
  widget.overflow = Gtk.Overflow.HIDDEN
  for (const label of labels) widget.append(label)

  const setClock = (value: BarClockView): void => {
    const rows = value.vertical
    const values = [
      rows.weekday,
      rows.month,
      rows.day,
      rows.time,
      rows.dayPeriod,
    ]
    for (let index = 0; index < labels.length; index += 1) {
      const text = values[index] ?? ""
      labels[index].label = text
      labels[index].visible = text.length > 0
    }
    updateAccessibleText(widget, value.text)
  }
  setClock(clock)

  return Object.freeze({
    widget,
    labels,
    setClock,
  })
}

export function BarSurface({
  application,
  monitor,
  namespace,
  surfaceId,
  edge,
  geometry,
  workspace,
  clock,
  motion,
}: BarSurfaceProps): BarSurfaceHandle {
  const { LEFT, RIGHT, TOP, BOTTOM } = Astal.WindowAnchor
  const orientation = panelOrientation(edge)
  const horizontal = orientation === "horizontal"
  const verticalWorkspace = horizontal
    ? null
    : createVerticalWorkspace(workspace)
  const verticalClock = horizontal
    ? null
    : createVerticalClock(clock)
  const anchor = edge === "top"
    ? TOP | LEFT | RIGHT
    : edge === "bottom"
      ? BOTTOM | LEFT | RIGHT
      : edge === "left"
        ? LEFT | TOP | BOTTOM
        : RIGHT | TOP | BOTTOM
  let layerWindow: Astal.Window | null = null
  let envelope: Gtk.Fixed | null = null
  let sizing: Gtk.Box | null = null
  let content: Gtk.Widget | null = null
  let workspaceLabel: Gtk.Label | null =
    verticalWorkspace?.labels[0] ?? null
  let clockLabel: Gtk.Label | null = verticalClock?.labels[0] ?? null
  let destroyed = false
  let realizeSignal = 0
  let radiusProvider: Gtk.CssProvider | null = null
  let appliedRadius: number | null = null
  let currentMonitorRect = geometry?.monitorRect ?? null
  let currentRadius = geometry?.corners.topLeft ?? 0
  let destinationGeometry = geometry
  let envelopeExtent = geometry?.envelopeExtent ?? 0
  let exclusiveZone = geometry ? barReservedExtent(geometry) : 0
  let hidden = false
  let motionEnabled = motion.enabled
  let motionDurationMs = motion.durationMs
  let morphTick = 0
  let morphStartUs: number | null = null
  let morphFrom: BarRect | null = null
  let morphTo: BarGeometry | null = null

  const anchoredEdge = edge === "top"
    ? Gtk4LayerShell.Edge.TOP
    : edge === "bottom"
      ? Gtk4LayerShell.Edge.BOTTOM
      : edge === "left"
        ? Gtk4LayerShell.Edge.LEFT
        : Gtk4LayerShell.Edge.RIGHT

  let appliedEnvelopeExtent: number | null = null
  const setEnvelopeExtent = (nextEnvelopeExtent: number): void => {
    if (!sizing) return
    // The morph calls through here every frame with an unchanged envelope;
    // re-requesting the same size would force a full relayout per frame.
    if (appliedEnvelopeExtent === nextEnvelopeExtent) return
    appliedEnvelopeExtent = nextEnvelopeExtent
    if (horizontal) {
      sizing.widthRequest = -1
      sizing.heightRequest = nextEnvelopeExtent
      if (layerWindow) {
        layerWindow.set_default_size(0, nextEnvelopeExtent)
      }
    } else {
      sizing.widthRequest = nextEnvelopeExtent
      sizing.heightRequest = -1
      if (layerWindow) {
        layerWindow.set_default_size(nextEnvelopeExtent, 0)
      }
    }
    sizing.queue_resize()
    layerWindow?.queue_resize()
  }

  const setInputRegion = (rect: BarRect | null): void => {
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

  /**
   * Installs the input region for the panel's resting rectangle, or nothing
   * while hidden. The surface itself moves during compositor animation, and
   * input regions are surface-local, so the region needs no translation.
   */
  const applyInputRegion = (): void => {
    if (hidden || !currentMonitorRect) {
      setInputRegion(null)
      return
    }
    setInputRegion(monitorRectToSurfaceRect(
      edge,
      monitorSize(monitor),
      envelopeExtent,
      currentMonitorRect,
    ))
  }

  /**
   * Applies the hidden or visible placement to the live layer surface. The
   * anchored-edge margin is the only thing that moves the panel; Hyprland
   * animates the margin change like any other layer re-arrangement.
   */
  const applyHiddenPlacement = (): void => {
    if (!layerWindow) return
    Gtk4LayerShell.set_margin(
      layerWindow,
      anchoredEdge,
      hidden ? -envelopeExtent : 0,
    )
    Gtk4LayerShell.set_exclusive_zone(
      layerWindow,
      hidden ? 0 : exclusiveZone,
    )
    applyInputRegion()
  }

  const applyVisualGeometry = (
    monitorRect: BarRect,
    radius: number,
    nextEnvelopeExtent: number,
  ): void => {
    if (destroyed || !content || !envelope || !sizing) return
    const size = monitorSize(monitor)
    const rect = monitorRectToSurfaceRect(
      edge,
      size,
      nextEnvelopeExtent,
      monitorRect,
    )
    const surfaceWidth = horizontal ? size.width : nextEnvelopeExtent
    const surfaceHeight = horizontal ? nextEnvelopeExtent : size.height
    content.visible = true
    content.marginTop = 0
    content.marginBottom = 0
    content.marginStart = 0
    content.marginEnd = 0
    content.widthRequest = rect.width
    content.heightRequest = rect.height
    setEnvelopeExtent(nextEnvelopeExtent)
    if (radius !== appliedRadius) {
      if (!radiusProvider) {
        radiusProvider = new Gtk.CssProvider()
        content.get_style_context().add_provider(
          radiusProvider,
          Gtk.STYLE_PROVIDER_PRIORITY_USER,
        )
      }
      radiusProvider.load_from_string(
        `.hyprshelld-bar-surface { border-radius: ${radius}px; }`,
      )
      appliedRadius = radius
    }
    if (workspaceLabel && horizontal) {
      const maxCharacters = workspaceCharacterLimit(
        primarySpan(monitorRect, edge),
      )
      workspaceLabel.maxWidthChars = maxCharacters
    }
    currentMonitorRect = Object.freeze({ ...monitorRect })
    currentRadius = radius
    envelopeExtent = nextEnvelopeExtent
    envelope.move(content, rect.x, rect.y)
    applyInputRegion()
    content.queue_resize()
  }

  const applyWorkspace = (value: BarWorkspaceView): void => {
    if (destroyed || !workspaceLabel) return
    if (verticalWorkspace) {
      verticalWorkspace.setWorkspace(value)
    } else {
      workspaceLabel.label = value.text
    }
    const labels = verticalWorkspace?.labels ?? [workspaceLabel]
    for (const label of labels) {
      if (value.available) {
        label.remove_css_class("hyprshelld-bar-unavailable")
      } else {
        label.add_css_class("hyprshelld-bar-unavailable")
      }
    }
  }

  const applyClock = (value: BarClockView): void => {
    if (destroyed || !clockLabel) return
    if (verticalClock) {
      verticalClock.setClock(value)
    } else {
      clockLabel.label = value.text
    }
    const labels = verticalClock?.labels ?? [clockLabel]
    for (const label of labels) {
      if (value.available) {
        label.remove_css_class("hyprshelld-bar-unavailable")
      } else {
        label.add_css_class("hyprshelld-bar-unavailable")
      }
    }
  }

  const cancelMorph = (): void => {
    if (morphTick !== 0 && layerWindow) {
      layerWindow.remove_tick_callback(morphTick)
    }
    morphTick = 0
    morphStartUs = null
    morphFrom = null
    morphTo = null
  }

  const finishMorph = (): void => {
    const value = morphTo
    cancelMorph()
    if (!value) return
    applyVisualGeometry(
      value.monitorRect,
      value.corners.topLeft,
      value.envelopeExtent,
    )
  }

  const morphEligible = (value: BarGeometry): boolean =>
    motionEnabled &&
    motionDurationMs > 0 &&
    !hidden &&
    currentMonitorRect !== null &&
    layerWindow !== null &&
    layerWindow.get_mapped() &&
    Gtk.Settings.get_default()?.gtk_enable_animations !== false &&
    !barRectEquals(currentMonitorRect, value.monitorRect)

  /**
   * Glides the content from its current rectangle to the new geometry.
   *
   * The layer surface itself never moves — the content travels inside the
   * constant envelope, and the input region travels with it each frame, so
   * the compositor derives the glass rectangle from the same committed
   * state the frame was drawn with. The destination radius and envelope
   * apply from the first frame: the glass target is published once at the
   * destination shape, and holding the larger envelope keeps every
   * intermediate rectangle inside the surface.
   */
  const beginMorph = (value: BarGeometry): void => {
    const from = currentMonitorRect
    if (!from || !layerWindow) return
    morphFrom = Object.freeze({ ...from })
    morphTo = value
    morphStartUs = null
    const heldEnvelope = Math.max(envelopeExtent, value.envelopeExtent)
    if (morphTick !== 0) return
    morphTick = layerWindow.add_tick_callback((widget, frameClock) => {
      const to = morphTo
      const origin = morphFrom
      if (destroyed || !to || !origin) {
        morphTick = 0
        return GLib.SOURCE_REMOVE
      }
      const nowUs = frameClock.get_frame_time()
      morphStartUs ??= nowUs
      const progress = Math.min(
        1,
        (nowUs - morphStartUs) / (motionDurationMs * 1000),
      )
      if (progress >= 1) {
        morphTick = 0
        finishMorph()
        return GLib.SOURCE_REMOVE
      }
      const eased = 1 - (1 - progress) ** 3
      applyVisualGeometry(
        Object.freeze({
          x: origin.x + (to.monitorRect.x - origin.x) * eased,
          y: origin.y + (to.monitorRect.y - origin.y) * eased,
          width: origin.width +
            (to.monitorRect.width - origin.width) * eased,
          height: origin.height +
            (to.monitorRect.height - origin.height) * eased,
        }),
        to.corners.topLeft,
        Math.max(heldEnvelope, to.envelopeExtent),
      )
      return GLib.SOURCE_CONTINUE
    })
  }

  const applyGeometry = (value: BarGeometry | null): void => {
    if (destroyed || !content || !envelope || !sizing) return
    destinationGeometry = value
    if (!value) {
      cancelMorph()
      content.visible = false
      setEnvelopeExtent(0)
      currentMonitorRect = null
      currentRadius = 0
      envelopeExtent = 0
      exclusiveZone = 0
      applyHiddenPlacement()
      return
    }
    // The reserved band snaps to its destination immediately either way:
    // windows settle once while the panel glides into the space.
    if (morphEligible(value)) {
      beginMorph(value)
    } else {
      cancelMorph()
      applyVisualGeometry(
        value.monitorRect,
        value.corners.topLeft,
        value.envelopeExtent,
      )
    }
    exclusiveZone = barReservedExtent(value)
    // A geometry change while hidden keeps the panel hidden: the new envelope
    // needs a matching negative margin, not a reveal.
    applyHiddenPlacement()
  }

  const window = (
    <window
      name={`bar-${surfaceId}`}
      application={application}
      namespace={namespace}
      class="hyprshelld-bar-window"
      gdkmonitor={monitor}
      anchor={anchor}
      exclusivity={Astal.Exclusivity.EXCLUSIVE}
      keymode={Astal.Keymode.NONE}
      layer={Astal.Layer.OVERLAY}
    >
      <fixed
        hexpand
        vexpand
        $={(widget) => {
          envelope = widget
          widget.overflow = Gtk.Overflow.HIDDEN
          applyGeometry(geometry)
        }}
      >
        <centerbox
          cssName="centerbox"
          class={`hyprshelld-bar-surface hyprshelld-bar-${orientation}`}
          orientation={horizontal
            ? Gtk.Orientation.HORIZONTAL
            : Gtk.Orientation.VERTICAL}
          shrinkCenterLast
          $={(widget) => {
            content = widget
            applyGeometry(geometry)
          }}
        >
          <box
            $type="start"
            class="hyprshelld-bar-region hyprshelld-bar-region-start"
            hexpand
            vexpand={!horizontal}
            halign={Gtk.Align.FILL}
          >
            {horizontal
              ? (
                <label
                  class="hyprshelld-bar-workspace"
                  label={workspace.text}
                  ellipsize={Pango.EllipsizeMode.END}
                  maxWidthChars={workspaceCharacterLimit(
                    geometry ? primarySpan(geometry.monitorRect, edge) : 0,
                  )}
                  singleLineMode
                  xalign={0}
                  $={(label) => {
                    workspaceLabel = label
                    applyWorkspace(workspace)
                  }}
                />
              )
              : verticalWorkspace!.widget}
          </box>
          <box
            $type="center"
            class="hyprshelld-bar-region hyprshelld-bar-region-center"
            hexpand={!horizontal}
            halign={Gtk.Align.FILL}
          >
            {horizontal
              ? (
                <label
                  class="hyprshelld-bar-clock"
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
              )
              : verticalClock!.widget}
          </box>
          <box
            $type="end"
            class="hyprshelld-bar-region hyprshelld-bar-region-end"
            hexpand
            vexpand={!horizontal}
            halign={horizontal ? Gtk.Align.END : Gtk.Align.FILL}
            valign={horizontal ? Gtk.Align.FILL : Gtk.Align.END}
          />
        </centerbox>
      </fixed>
    </window>
  ) as Astal.Window
  layerWindow = window
  const movingPlane = window.get_child() as Gtk.Fixed
  window.set_child(null)
  sizing = new Gtk.Box({
    hexpand: true,
    vexpand: true,
  })
  const clippedEnvelope = new Gtk.Overlay({
    hexpand: true,
    vexpand: true,
    overflow: Gtk.Overflow.HIDDEN,
  })
  clippedEnvelope.set_child(sizing)
  clippedEnvelope.add_overlay(movingPlane)
  clippedEnvelope.set_measure_overlay(movingPlane, false)
  clippedEnvelope.set_clip_overlay(movingPlane, true)
  window.set_child(clippedEnvelope)
  Gtk4LayerShell.set_layer(window, Gtk4LayerShell.Layer.OVERLAY)
  realizeSignal = window.connect("realize", () => {
    applyInputRegion()
  })
  applyGeometry(geometry)
  window.visible = true

  return {
    window,
    transitionStatus(): BarTransitionStatus {
      return Object.freeze({
        state: morphTick !== 0 ? ("morphing" as const) : ("settled" as const),
        current: currentMonitorRect
          ? Object.freeze({
              rect: currentMonitorRect,
              radius: currentRadius,
            })
          : null,
        destination: destinationGeometry
          ? Object.freeze({
              rect: destinationGeometry.monitorRect,
              radius: destinationGeometry.corners.topLeft,
            })
          : null,
        envelopeExtent,
        exclusiveZone: hidden ? 0 : exclusiveZone,
        reducedMotion:
          Gtk.Settings.get_default()?.gtk_enable_animations === false,
      })
    },
    setGlassReady(ready: boolean): void {
      if (destroyed || !content) return
      if (ready) {
        content.add_css_class("hyprshelld-bar-glass")
      } else {
        content.remove_css_class("hyprshelld-bar-glass")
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
    setHidden(next: boolean): void {
      if (destroyed || hidden === next) return
      // A hide mid-glide lands the content first: the margin slide must
      // carry the finished panel off, not a half-travelled one.
      if (next) finishMorph()
      hidden = next
      applyHiddenPlacement()
    },
    setMotion(next: BarMotionSettings): void {
      motionEnabled = next.enabled
      motionDurationMs = next.durationMs
      if (!motionEnabled) finishMorph()
    },
    destroy(): void {
      if (destroyed) return
      destroyed = true
      if (morphTick !== 0) {
        window.remove_tick_callback(morphTick)
        morphTick = 0
      }
      if (realizeSignal !== 0) {
        window.disconnect(realizeSignal)
        realizeSignal = 0
      }
      content?.remove_css_class("hyprshelld-bar-glass")
      if (content && radiusProvider) {
        content.get_style_context().remove_provider(radiusProvider)
      }
      radiusProvider = null
      window.destroy()
      content = null
      envelope = null
      sizing = null
      layerWindow = null
      workspaceLabel = null
      clockLabel = null
    },
  }
}
