import Pango from "gi://Pango?version=1.0"
import Gtk4LayerShell from "gi://Gtk4LayerShell?version=1.0"
import { Astal, Gdk, Gtk } from "ags/gtk4"

import {
  BAR_CONTENT_HEIGHT,
  barReservedHeight,
  type BarGeometry,
} from "./geometry.ts"
import { workspaceCharacterLimit } from "./layout.ts"
import type { BarClockView, BarWorkspaceView } from "./types.ts"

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
  let content: Gtk.Widget | null = null
  let workspaceLabel: Gtk.Label | null = null
  let clockLabel: Gtk.Label | null = null
  let destroyed = false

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
    if (destroyed || !content) return
    const margins = value?.margins ?? { top: 0, right: 0, bottom: 0, left: 0 }
    content.marginTop = margins.top
    content.marginBottom = margins.bottom
    content.marginStart = margins.left
    content.marginEnd = margins.right
    content.heightRequest = value?.rect.height ?? BAR_CONTENT_HEIGHT
    if (value?.attachment === "attached") {
      content.add_css_class("hgs-bar-attached")
    } else {
      content.remove_css_class("hgs-bar-attached")
    }
    if (workspaceLabel) {
      workspaceLabel.maxWidthChars = workspaceCharacterLimit(
        value?.rect.width ?? 0,
      )
    }
    if (layerWindow) {
      Gtk4LayerShell.set_exclusive_zone(
        layerWindow,
        value ? barReservedHeight(value) : 0,
      )
    }
    content.queue_resize()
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
    </window>
  ) as Astal.Window
  layerWindow = window
  applyGeometry(geometry)

  return {
    window,
    setGlassReady(ready: boolean): void {
      if (destroyed || !content) return
      if (ready) {
        content.add_css_class("hgs-bar-glass")
      } else {
        content.remove_css_class("hgs-bar-glass")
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
      content?.remove_css_class("hgs-bar-glass")
      window.destroy()
      content = null
      layerWindow = null
      workspaceLabel = null
      clockLabel = null
    },
  }
}
