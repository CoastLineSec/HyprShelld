import Pango from "gi://Pango?version=1.0"
import Gtk4LayerShell from "gi://Gtk4LayerShell?version=1.0"
import Cairo from "cairo"
import { Astal, Gdk, Gtk } from "ags/gtk4"

import {
  barReservedExtent,
  monitorRectToSurfaceRect,
  panelOrientation,
  type BarGeometry,
  type BarMonitorGeometry,
  type BarRect,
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
import type { DashPanelEdge } from "../dash/types.ts"
import type { FluidGlassPresentationMorph } from "../services/fluidglass/types.ts"
import { verticalWorkspacePresentation } from "./verticalItems.ts"

interface BarSurfaceProps {
  application: Gtk.Application
  monitor: Gdk.Monitor
  namespace: string
  surfaceId: string
  edge: DashPanelEdge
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
  const id = compactLabel("hgs-bar-workspace-id", 5)
  const name = compactLabel("hgs-bar-workspace-name", 4)
  const labels = Object.freeze([id, name])
  widget.add_css_class("hgs-bar-workspace")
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
  const weekday = compactLabel("hgs-bar-clock-date", 5)
  const month = compactLabel("hgs-bar-clock-date", 5)
  const day = compactLabel("hgs-bar-clock-date", 5)
  const time = compactLabel("hgs-bar-clock-time", 5)
  const dayPeriod = compactLabel("hgs-bar-clock-period", 5)
  const labels = Object.freeze([
    weekday,
    month,
    day,
    time,
    dayPeriod,
  ])
  widget.add_css_class("hgs-bar-clock")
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
  let envelope: Gtk.Widget | null = null
  let content: Gtk.Widget | null = null
  let workspaceLabel: Gtk.Label | null =
    verticalWorkspace?.labels[0] ?? null
  let clockLabel: Gtk.Label | null = verticalClock?.labels[0] ?? null
  let destroyed = false
  let tickCallback = 0
  let realizeSignal = 0
  let radiusProvider: Gtk.CssProvider | null = null
  let appliedRadius: number | null = null
  let transitionRevision = 0
  const prepareWaiters = new Set<() => void>()
  let currentMonitorRect = geometry?.monitorRect ?? null
  let currentRadius = geometry?.corners.topLeft ?? 0
  let destinationGeometry = geometry
  let transitionState: BarTransitionStatus["state"] = "settled"
  let activeMorph: FluidGlassPresentationMorph | null = null
  let envelopeExtent = geometry?.envelopeExtent ?? 0
  let exclusiveZone = geometry ? barReservedExtent(geometry) : 0

  const removeTickCallback = (): void => {
    transitionRevision += 1
    if (tickCallback !== 0 && content) {
      content.remove_tick_callback(tickCallback)
    }
    tickCallback = 0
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

  const applyVisualGeometry = (
    monitorRect: BarRect,
    radius: number,
    nextEnvelopeExtent: number,
  ): void => {
    if (destroyed || !content || !envelope) return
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
    content.marginTop = Math.max(0, rect.y)
    content.marginBottom = Math.max(
      0,
      surfaceHeight - rect.y - rect.height,
    )
    content.marginStart = Math.max(0, rect.x)
    content.marginEnd = Math.max(
      0,
      surfaceWidth - rect.x - rect.width,
    )
    content.widthRequest = rect.width
    content.heightRequest = rect.height
    if (horizontal) {
      envelope.widthRequest = -1
      envelope.heightRequest = nextEnvelopeExtent
    } else {
      envelope.widthRequest = nextEnvelopeExtent
      envelope.heightRequest = -1
    }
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
    if (workspaceLabel && horizontal) {
      const maxCharacters = workspaceCharacterLimit(
        primarySpan(monitorRect, edge),
      )
      workspaceLabel.maxWidthChars = maxCharacters
    }
    currentMonitorRect = Object.freeze({ ...monitorRect })
    currentRadius = radius
    envelopeExtent = nextEnvelopeExtent
    setInputRegion(rect)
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
        label.remove_css_class("hgs-bar-unavailable")
      } else {
        label.add_css_class("hgs-bar-unavailable")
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
        label.remove_css_class("hgs-bar-unavailable")
      } else {
        label.add_css_class("hgs-bar-unavailable")
      }
    }
  }

  const applyGeometry = (value: BarGeometry | null): void => {
    if (destroyed || !content || !envelope) return
    removeTickCallback()
    transitionState = "settled"
    activeMorph = null
    destinationGeometry = value
    if (!value) {
      content.visible = false
      envelope.widthRequest = horizontal ? -1 : 0
      envelope.heightRequest = horizontal ? 0 : -1
      currentMonitorRect = null
      currentRadius = 0
      envelopeExtent = 0
      setInputRegion(null)
      if (layerWindow) Gtk4LayerShell.set_exclusive_zone(layerWindow, 0)
      exclusiveZone = 0
      return
    }
    applyVisualGeometry(
      value.monitorRect,
      value.corners.topLeft,
      value.envelopeExtent,
    )
    if (layerWindow) {
      Gtk4LayerShell.set_exclusive_zone(
        layerWindow,
        barReservedExtent(value),
      )
      exclusiveZone = barReservedExtent(value)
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
      anchor={anchor}
      exclusivity={Astal.Exclusivity.EXCLUSIVE}
      keymode={Astal.Keymode.NONE}
      layer={Astal.Layer.TOP}
    >
      <box
        orientation={horizontal
          ? Gtk.Orientation.VERTICAL
          : Gtk.Orientation.HORIZONTAL}
        $={(widget) => {
          envelope = widget
          applyGeometry(geometry)
        }}
      >
        <centerbox
          cssName="centerbox"
          class={`hgs-bar-surface hgs-bar-${orientation}`}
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
            class="hgs-bar-region hgs-bar-region-start"
            hexpand
            vexpand={!horizontal}
            halign={Gtk.Align.FILL}
          >
            {horizontal
              ? (
                <label
                  class="hgs-bar-workspace"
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
            class="hgs-bar-region hgs-bar-region-center"
            hexpand={!horizontal}
            halign={Gtk.Align.FILL}
          >
            {horizontal
              ? (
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
              )
              : verticalClock!.widget}
          </box>
          <box
            $type="end"
            class="hgs-bar-region hgs-bar-region-end"
            hexpand
            vexpand={!horizontal}
            halign={horizontal ? Gtk.Align.END : Gtk.Align.FILL}
            valign={horizontal ? Gtk.Align.FILL : Gtk.Align.END}
          />
        </centerbox>
      </box>
    </window>
  ) as Astal.Window
  layerWindow = window
  realizeSignal = window.connect("realize", () => {
    if (!currentMonitorRect) {
      setInputRegion(null)
      return
    }
    setInputRegion(
      monitorRectToSurfaceRect(
        edge,
        monitorSize(monitor),
        envelopeExtent,
        currentMonitorRect,
      ),
    )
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
        coordinateSpace: activeMorph?.coordinateSpace ?? null,
        source: activeMorph?.source ?? null,
        current: currentMonitorRect
          ? Object.freeze({
              rect: currentMonitorRect,
              radius: currentRadius,
            })
          : null,
        destination: activeMorph?.destination ?? (
          destinationGeometry
            ? Object.freeze({
                rect: destinationGeometry.monitorRect,
                radius: destinationGeometry.corners.topLeft,
              })
            : null
        ),
        durationMs: activeMorph?.durationMs ?? null,
        envelopeExtent,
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
      const transitionEnvelopeExtent = Math.max(
        previousDestination?.envelopeExtent ?? 0,
        value.envelopeExtent,
        envelopeExtent,
      )
      if (horizontal) {
        envelope.heightRequest = transitionEnvelopeExtent
      } else {
        envelope.widthRequest = transitionEnvelopeExtent
      }
      Gtk4LayerShell.set_exclusive_zone(
        window,
        barReservedExtent(value),
      )
      exclusiveZone = barReservedExtent(value)
      if (currentMonitorRect) {
        applyVisualGeometry(
          currentMonitorRect,
          currentRadius,
          transitionEnvelopeExtent,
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
        rect: morph.coordinateSpace === "output-local"
          ? value.monitorRect
          : value.surfaceRect,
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
      const transitionEnvelopeExtent = Math.max(
        envelopeExtent,
        value.envelopeExtent,
      )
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
          transitionEnvelopeExtent,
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
