import { Astal, Gdk, Gtk } from "ags/gtk4"

interface FoundationSurfaceProps {
  application: Gtk.Application
  monitor: Gdk.Monitor
  namespace: string
  outputId: string
  surfaceId: string
}

export interface FoundationSurfaceGeometry {
  readonly x: number
  readonly y: number
  readonly width: number
  readonly height: number
}

export const FOUNDATION_SURFACE_METRICS = Object.freeze({
  horizontalMargin: 12,
  verticalMargin: 8,
  contentHeight: 44,
  radius: 18,
})

export interface FoundationSurfaceHandle {
  readonly window: Astal.Window
  setGlassReady(ready: boolean): void
  destroy(): void
}

export function FoundationSurface({
  application,
  monitor,
  namespace,
  outputId,
  surfaceId,
}: FoundationSurfaceProps): FoundationSurfaceHandle {
  const { LEFT, RIGHT, TOP } = Astal.WindowAnchor
  let content: Gtk.Widget | null = null
  let destroyed = false

  const window = (
    <window
      name={`foundation-${surfaceId}`}
      application={application}
      namespace={namespace}
      class="hgs-foundation-window"
      visible
      gdkmonitor={monitor}
      anchor={TOP | LEFT | RIGHT}
      exclusivity={Astal.Exclusivity.IGNORE}
      keymode={Astal.Keymode.NONE}
      layer={Astal.Layer.TOP}
    >
      <centerbox
        cssName="centerbox"
        class="hgs-foundation-surface"
        $={(widget) => {
          content = widget
        }}
      >
        <box $type="start" hexpand>
          <label class="hgs-foundation-title" label="HyprGlassShell" />
        </box>
        <box $type="center">
          <label class="hgs-foundation-output" label={outputId} />
        </box>
        <box $type="end" hexpand halign={Gtk.Align.END}>
          <label class="hgs-foundation-status" label="Foundation" />
        </box>
      </centerbox>
    </window>
  ) as Astal.Window

  return {
    window,
    setGlassReady(ready: boolean): void {
      if (destroyed || !content) return
      if (ready) {
        content.add_css_class("hgs-foundation-glass")
      } else {
        content.remove_css_class("hgs-foundation-glass")
      }
    },
    destroy(): void {
      if (destroyed) return
      destroyed = true
      content?.remove_css_class("hgs-foundation-glass")
      window.destroy()
      content = null
    },
  }
}
