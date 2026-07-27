import Pango from "gi://Pango?version=1.0"
import { Astal, Gdk, Gtk } from "ags/gtk4"

import { workspaceCharacterLimit } from "./layout.ts"
import type { BarClockView, BarWorkspaceView } from "./types.ts"

interface BarSurfaceProps {
  application: Gtk.Application
  monitor: Gdk.Monitor
  namespace: string
  surfaceId: string
  layoutWidth: number
  workspace: BarWorkspaceView
  clock: BarClockView
}

export interface BarSurfaceGeometry {
  readonly x: number
  readonly y: number
  readonly width: number
  readonly height: number
}

export const BAR_SURFACE_METRICS = Object.freeze({
  horizontalMargin: 12,
  verticalMargin: 8,
  contentHeight: 44,
  radius: 18,
})

export interface BarSurfaceHandle {
  readonly window: Astal.Window
  setGlassReady(ready: boolean): void
  setLayoutWidth(width: number): void
  setWorkspace(workspace: BarWorkspaceView): void
  setClock(clock: BarClockView): void
  destroy(): void
}

export function BarSurface({
  application,
  monitor,
  namespace,
  surfaceId,
  layoutWidth,
  workspace,
  clock,
}: BarSurfaceProps): BarSurfaceHandle {
  const { LEFT, RIGHT, TOP } = Astal.WindowAnchor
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
            maxWidthChars={workspaceCharacterLimit(layoutWidth)}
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
    setLayoutWidth(width: number): void {
      if (destroyed || !workspaceLabel) return
      workspaceLabel.maxWidthChars = workspaceCharacterLimit(width)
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
      workspaceLabel = null
      clockLabel = null
    },
  }
}
