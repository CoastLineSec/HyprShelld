import Adw from "gi://Adw?version=1"
import Gdk from "gi://Gdk?version=4.0"
import Gtk from "gi://Gtk?version=4.0"

import { builtinPalette, builtinPalettes } from "../../colors/catalog.ts"
import type {
  BuiltinPaletteId,
  ColorPaletteBundle,
  SemanticColorRole,
} from "../../colors/types.ts"
import { readShellStatus } from "../shellStatus.ts"
import { configurationStore } from "../store.ts"
import { writingPage } from "./writingPage.ts"

const PREVIEW_ROLES: readonly Readonly<{
  role: SemanticColorRole
  foreground: SemanticColorRole
  label: string
}>[] = [
  { role: "canvas", foreground: "onCanvas", label: "Canvas" },
  { role: "surface", foreground: "onSurface", label: "Surface" },
  { role: "surfaceRaised", foreground: "onSurfaceRaised", label: "Raised" },
  { role: "surfaceOverlay", foreground: "onSurfaceOverlay", label: "Overlay" },
  { role: "accent", foreground: "onAccent", label: "Accent" },
  { role: "companion", foreground: "onCompanion", label: "Companion" },
  { role: "secondary", foreground: "onSecondary", label: "Secondary" },
  { role: "tertiary", foreground: "onTertiary", label: "Tertiary" },
  { role: "error", foreground: "onError", label: "Error" },
  { role: "warning", foreground: "onWarning", label: "Warning" },
  { role: "success", foreground: "onSuccess", label: "Success" },
  { role: "info", foreground: "onInfo", label: "Info" },
]

function roleCard(
  scheme: "dark" | "light",
  index: number,
  labelText: string,
  color: string,
): Gtk.Widget {
  const box = new Gtk.Box({ orientation: Gtk.Orientation.VERTICAL, spacing: 2 })
  box.add_css_class("hyprshelld-colors-role")
  box.add_css_class(`hyprshelld-colors-${scheme}-${index}`)
  const label = new Gtk.Label({ label: labelText, xalign: 0 })
  label.add_css_class("hyprshelld-colors-role-name")
  const value = new Gtk.Label({ label: color, xalign: 0 })
  value.add_css_class("hyprshelld-colors-role-value")
  box.append(label)
  box.append(value)
  return box
}

function schemeBoard(
  bundle: ColorPaletteBundle,
  mode: "dark" | "light",
): Gtk.Widget {
  const board = new Gtk.Box({ orientation: Gtk.Orientation.VERTICAL, spacing: 10 })
  board.add_css_class("hyprshelld-colors-board")
  const title = new Gtk.Label({
    label: mode === "dark" ? "Dark" : "Light",
    xalign: 0,
  })
  title.add_css_class("heading")
  board.append(title)
  const grid = new Gtk.Grid({ columnSpacing: 8, rowSpacing: 8 })
  const colors = bundle.schemes[mode]
  PREVIEW_ROLES.forEach(({ role, label }, index) => {
    grid.attach(roleCard(mode, index, label, colors[role]), index % 2, Math.floor(index / 2), 1, 1)
  })
  board.append(grid)
  return board
}

function previewCss(bundle: ColorPaletteBundle): string {
  return (["dark", "light"] as const).flatMap((mode) => {
    const colors = bundle.schemes[mode]
    return PREVIEW_ROLES.map(({ role, foreground }, index) =>
      `.hyprshelld-colors-${mode}-${index} { background-color: ${colors[role]}; color: ${colors[foreground]}; }`
    )
  }).join("\n")
}

export function buildColorsPage(): Gtk.Widget {
  const store = configurationStore()
  const { widget, page, change, start } = writingPage()
  const palettes = builtinPalettes()
  const display = Gdk.Display.get_default()
  let provider: Gtk.CssProvider | null = null

  const source = new Adw.PreferencesGroup({
    title: "Palette",
    description:
      "Choose a complete dark and light palette. This does not yet recolor the shell or applications.",
  })
  const choice = new Adw.ComboRow({
    title: "Built-in Palette",
    model: Gtk.StringList.new(palettes.map(({ displayName }) => displayName)),
  })
  source.add(choice)
  page.add(source)

  const preview = new Adw.PreferencesGroup({ title: "Preview" })
  const previewBox = new Gtk.Box({
    orientation: Gtk.Orientation.HORIZONTAL,
    homogeneous: true,
    spacing: 12,
  })
  preview.add(previewBox)
  page.add(preview)

  const provenance = new Adw.ActionRow({ title: "Source", selectable: false })
  const details = new Adw.PreferencesGroup({ title: "About this palette" })
  details.add(provenance)
  page.add(details)

  const service = new Adw.ActionRow({ title: "HyprShellColord", selectable: false })
  const serviceGroup = new Adw.PreferencesGroup({ title: "Service" })
  serviceGroup.add(service)
  page.add(serviceGroup)

  const showPalette = (id: BuiltinPaletteId): void => {
    const palette = builtinPalette(id)
    while (previewBox.get_first_child()) {
      previewBox.remove(previewBox.get_first_child()!)
    }
    previewBox.append(schemeBoard(palette, "dark"))
    previewBox.append(schemeBoard(palette, "light"))
    provenance.set_subtitle(
      `${palette.provenance.source} — ${palette.provenance.license} — ${palette.provenance.reference}`,
    )
    if (display && provider) {
      Gtk.StyleContext.remove_provider_for_display(display, provider)
    }
    provider = new Gtk.CssProvider()
    provider.load_from_string(previewCss(palette))
    if (display) {
      Gtk.StyleContext.add_provider_for_display(
        display,
        provider,
        Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION,
      )
    }
  }

  choice.connect("notify::selected", () => {
    const palette = palettes[choice.get_selected()]
    if (!palette) return
    const id = palette.paletteId.slice("builtin:".length) as BuiltinPaletteId
    showPalette(id)
    change(["colors", "source"], { kind: "builtin", id })
  })

  widget.connect("destroy", () => {
    if (display && provider) {
      Gtk.StyleContext.remove_provider_for_display(display, provider)
      provider = null
    }
  })

  start(() => {
    const configured = store.effectiveValue(["colors", "source", "id"])
    const index = palettes.findIndex(
      ({ paletteId }) => paletteId === `builtin:${configured}`,
    )
    choice.set_selected(index < 0 ? 0 : index)
    showPalette((configured ?? "coastline") as BuiltinPaletteId)
  })

  readShellStatus().then((status) => {
    if (status.kind === "not-running") {
      service.set_subtitle("Shell not running; selection can still be saved")
      return
    }
    if (status.kind === "unavailable") {
      service.set_subtitle("Status unavailable")
      return
    }
    const colors = status.status.colors
    const component = status.status.components.find(({ id }) => id === "colors")
    service.set_subtitle(
      colors?.palette
        ? `${component?.state ?? colors.state} — ${colors.palette.displayName} generation ${colors.palette.serviceGeneration}`
        : `${component?.state ?? "unavailable"} — no palette published`,
    )
  }).catch(() => service.set_subtitle("Status unavailable"))

  return widget
}
