import { Astal, Gdk, Gtk } from "ags/gtk4"

interface FoundationSurfaceProps {
  application: Gtk.Application
  monitor: Gdk.Monitor
  outputId: string
  surfaceId: string
}

export function FoundationSurface({
  application,
  monitor,
  outputId,
  surfaceId,
}: FoundationSurfaceProps): Astal.Window {
  const { LEFT, RIGHT, TOP } = Astal.WindowAnchor

  return (
    <window
      name={`foundation-${surfaceId}`}
      application={application}
      namespace={`hgs:foundation:${surfaceId}`}
      class="hgs-foundation-window"
      visible
      gdkmonitor={monitor}
      anchor={TOP | LEFT | RIGHT}
      exclusivity={Astal.Exclusivity.IGNORE}
      keymode={Astal.Keymode.NONE}
      layer={Astal.Layer.TOP}
    >
      <centerbox cssName="centerbox" class="hgs-foundation-surface">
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
}
