import Adw from "gi://Adw?version=1"
import Gtk from "gi://Gtk?version=4.0"

import type { DashPanelEdge } from "../dash/types.ts"

export interface DashPanelPreviewState {
  readonly edge: DashPanelEdge
  readonly enabled: boolean
  readonly glassEnabled: boolean
  readonly roundness: number
  readonly margins: Readonly<{
    top: number
    right: number
    bottom: number
    left: number
  }>
}

export interface DashPanelPreview {
  readonly widget: Adw.PreferencesGroup
  update(state: DashPanelPreviewState): void
}

const PREVIEW_PANEL_THICKNESS = 18
const MAX_PREVIEW_MARGIN = 28
const PREVIEW_MARGIN_SCALE = 0.65

function previewMargin(value: number): number {
  return Math.min(MAX_PREVIEW_MARGIN, Math.round(value * PREVIEW_MARGIN_SCALE))
}

/** A compact visual check of the exact values being edited on the page. */
export function createDashPanelPreview(): DashPanelPreview {
  const group = new Adw.PreferencesGroup({
    title: "Preview",
    description: "The current floating panel geometry",
  })

  const windowBody = new Gtk.Box({ orientation: Gtk.Orientation.VERTICAL })
  windowBody.add_css_class("hyprshelld-settings-preview-window")
  const windowHeader = new Gtk.Box()
  windowHeader.add_css_class("hyprshelld-settings-preview-window-header")
  windowBody.append(windowHeader)

  const desktop = new Gtk.Overlay({ child: windowBody })
  desktop.add_css_class("hyprshelld-settings-preview-desktop")

  const material = new Gtk.Box()
  material.add_css_class("hyprshelld-settings-preview-material")
  desktop.add_overlay(material)

  const frame = new Gtk.Box({ orientation: Gtk.Orientation.VERTICAL })
  frame.add_css_class("hyprshelld-settings-preview-frame")
  frame.append(desktop)

  const caption = new Gtk.Label({ xalign: 0 })
  caption.add_css_class("hyprshelld-settings-preview-caption")
  frame.append(caption)
  group.add(frame)

  let radiusProvider: Gtk.CssProvider | null = null

  const update = (state: DashPanelPreviewState): void => {
    const horizontal = state.edge === "top" || state.edge === "bottom"
    const start = state.edge === "top" || state.edge === "left"

    material.set_hexpand(horizontal)
    material.set_vexpand(!horizontal)
    material.set_halign(
      horizontal ? Gtk.Align.FILL : start ? Gtk.Align.START : Gtk.Align.END,
    )
    material.set_valign(
      horizontal ? (start ? Gtk.Align.START : Gtk.Align.END) : Gtk.Align.FILL,
    )
    material.set_size_request(
      horizontal ? -1 : PREVIEW_PANEL_THICKNESS,
      horizontal ? PREVIEW_PANEL_THICKNESS : -1,
    )
    material.set_margin_top(previewMargin(state.margins.top))
    material.set_margin_end(previewMargin(state.margins.right))
    material.set_margin_bottom(previewMargin(state.margins.bottom))
    material.set_margin_start(previewMargin(state.margins.left))

    material.remove_css_class("neutral")
    material.remove_css_class("disabled")
    if (!state.glassEnabled) material.add_css_class("neutral")
    if (!state.enabled) material.add_css_class("disabled")

    if (!radiusProvider) {
      radiusProvider = new Gtk.CssProvider()
      material.get_style_context().add_provider(
        radiusProvider,
        Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION + 1,
      )
    }
    radiusProvider.load_from_string(
      `.hyprshelld-settings-preview-material { border-radius: ${Math.min(24, state.roundness)}px; }`,
    )

    const edge = state.edge[0].toUpperCase() + state.edge.slice(1)
    const materialName = state.glassEnabled ? "Fluid Glass" : "Neutral material"
    caption.set_label(`${edge} edge · ${state.roundness}px roundness · ${materialName}`)
  }

  return { widget: group, update }
}
