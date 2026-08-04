import Adw from "gi://Adw?version=1"
import GLib from "gi://GLib?version=2.0"
import Gtk from "gi://Gtk?version=4.0"

import { readShellStatus } from "../shellStatus.ts"
import { configurationStore } from "../store.ts"
import { writingPage } from "./writingPage.ts"

export function buildThemesPage(): Gtk.Widget {
  const store = configurationStore()
  const { widget, page, change, start } = writingPage()

  const policy = new Adw.PreferencesGroup({
    title: "Theme",
    description:
      "Control the visual treatment HyprShelld applies. Turning it off restores native GTK styling.",
  })
  const enabled = new Adw.SwitchRow({
    title: "HyprShelld Theme",
    subtitle: "Apply the selected shell appearance",
  })
  const variant = new Adw.ComboRow({
    title: "Appearance",
    subtitle: "Choose the palette variant and matching glass calibration",
    model: Gtk.StringList.new(["Dark", "Light"]),
  })
  policy.add(enabled)
  policy.add(variant)
  page.add(policy)

  const shell = new Adw.PreferencesGroup({
    title: "Shell",
    description: "These controls affect every current Dash Panel instance.",
  })
  const colors = new Adw.SwitchRow({
    title: "Theme Colors",
    subtitle: "Use the palette selected on the Colors page",
  })
  const glass = new Adw.SwitchRow({
    title: "Fluid Glass Surfaces",
    subtitle: "Allow enabled shell surfaces to use Fluid Glass",
  })
  shell.add(colors)
  shell.add(glass)
  page.add(shell)

  const runtime = new Adw.PreferencesGroup({ title: "Current Presentation" })
  const applied = new Adw.ActionRow({
    title: "Checking HyprShellThemed…",
    subtitle: "The service may still be starting",
    selectable: false,
  })
  runtime.add(applied)
  page.add(runtime)

  const updateSensitivity = (): void => {
    const active = enabled.get_active()
    variant.set_sensitive(active)
    colors.set_sensitive(active)
    glass.set_sensitive(active)
  }

  enabled.connect("notify::active", () => {
    updateSensitivity()
    change(["theme", "enabled"], enabled.get_active())
  })
  variant.connect("notify::selected", () => {
    change(["theme", "variant"], variant.get_selected() === 1 ? "light" : "dark")
  })
  colors.connect("notify::active", () => {
    change(["theme", "shell", "colors"], colors.get_active())
  })
  glass.connect("notify::active", () => {
    change(["theme", "shell", "fluidGlass"], glass.get_active())
  })

  start(() => {
    enabled.set_active(store.effectiveValue(["theme", "enabled"]) === true)
    variant.set_selected(
      store.effectiveValue(["theme", "variant"]) === "light" ? 1 : 0,
    )
    colors.set_active(store.effectiveValue(["theme", "shell", "colors"]) === true)
    glass.set_active(
      store.effectiveValue(["theme", "shell", "fluidGlass"]) === true,
    )
    updateSensitivity()
  })

  GLib.idle_add(GLib.PRIORITY_DEFAULT_IDLE, () => {
    void readShellStatus().then((status) => {
      if (widget.get_root() === null) return
      if (status.kind === "not-running") {
        applied.set_title("HyprShelld is not running")
        applied.set_subtitle("Saved theme settings apply when the service starts")
        return
      }
      if (status.kind === "unavailable") {
        applied.set_title("Theme status unavailable")
        applied.set_subtitle(status.reason)
        return
      }
      const theme = status.status.theme
      if (!theme) {
        applied.set_title("HyprShellThemed is unavailable")
        applied.set_subtitle("Shell surfaces use native GTK styling")
        return
      }
      const source = theme.presentation.paletteId?.replace("builtin:", "")
      applied.set_title(
        theme.state === "palette"
          ? `${source ?? "Selected"} palette — ${theme.presentation.variant}`
          : theme.state === "degraded"
            ? "Native GTK fallback"
            : "Native GTK styling",
      )
      applied.set_subtitle(
        theme.presentation.fluidGlassEnabled
          ? "Fluid Glass surfaces are eligible"
          : theme.presentation.fallbackReason ?? "Fluid Glass surfaces are disabled",
      )
    })
    return GLib.SOURCE_REMOVE
  })

  return widget
}
