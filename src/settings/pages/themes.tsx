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

  const applications = new Adw.PreferencesGroup({
    title: "Applications",
    description:
      "Choose whether supported applications keep their own appearance or use HyprShelld Colors.",
  })
  const ghostty = new Adw.ComboRow({
    title: "Ghostty",
    subtitle:
      "Apply the active terminal palette without changing fonts or layout",
    model: Gtk.StringList.new(["App Default", "HyprShelld Colors"]),
  })
  applications.add(ghostty)
  page.add(applications)

  const runtime = new Adw.PreferencesGroup({ title: "Current Presentation" })
  const applied = new Adw.ActionRow({
    title: "Checking HyprShellThemed…",
    subtitle: "The service may still be starting",
    selectable: false,
  })
  runtime.add(applied)
  const ghosttyApplied = new Adw.ActionRow({
    title: "Ghostty — checking…",
    subtitle: "The application theme state is not available yet",
    selectable: false,
  })
  runtime.add(ghosttyApplied)
  page.add(runtime)

  const updateSensitivity = (): void => {
    const active = enabled.get_active()
    variant.set_sensitive(active)
    colors.set_sensitive(active)
    glass.set_sensitive(active)
    ghostty.set_sensitive(active)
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
  ghostty.connect("notify::selected", () => {
    change(
      ["theme", "applications", "ghostty", "mode"],
      ghostty.get_selected() === 1 ? "colors" : "default",
    )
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
    ghostty.set_selected(
      store.effectiveValue(["theme", "applications", "ghostty", "mode"]) ===
          "colors"
        ? 1
        : 0,
    )
    updateSensitivity()
  })

  GLib.idle_add(GLib.PRIORITY_DEFAULT_IDLE, () => {
    void readShellStatus().then((status) => {
      if (widget.get_root() === null) return
      if (status.kind === "not-running") {
        applied.set_title("HyprShelld is not running")
        applied.set_subtitle("Saved theme settings apply when the service starts")
        ghosttyApplied.set_title("Ghostty — waiting for HyprShelld")
        ghosttyApplied.set_subtitle(
          "Saved application settings remain available",
        )
        return
      }
      if (status.kind === "unavailable") {
        applied.set_title("Theme status unavailable")
        applied.set_subtitle(status.reason)
        ghosttyApplied.set_title("Ghostty — status unavailable")
        ghosttyApplied.set_subtitle(status.reason)
        return
      }
      const theme = status.status.theme
      if (!theme) {
        applied.set_title("HyprShellThemed is unavailable")
        applied.set_subtitle("Shell surfaces use native GTK styling")
        ghosttyApplied.set_title("Ghostty — App Default")
        ghosttyApplied.set_subtitle("HyprShellThemed is unavailable")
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
      const ghosttyTarget = theme.targets.find(
        ({ id }) => id === "ghostty",
      )
      if (!ghosttyTarget) {
        ghosttyApplied.set_title("Ghostty — status unavailable")
        ghosttyApplied.set_subtitle("No application theme status was reported")
        return
      }
      ghosttyApplied.set_title(
        ghosttyTarget.effectiveMode === "colors"
          ? "Ghostty — HyprShelld Colors"
          : "Ghostty — App Default",
      )
      ghosttyApplied.set_subtitle(
        ghosttyTarget.state === "applied"
          ? ghosttyTarget.reload === "reloaded"
            ? "Applied to the running terminal"
            : "Applied; new terminal windows use the selected colors"
          : ghosttyTarget.state === "retained"
            ? "The last valid colors remain active"
            : ghosttyTarget.fallbackReason ?? ghosttyTarget.state,
      )
    })
    return GLib.SOURCE_REMOVE
  })

  return widget
}
