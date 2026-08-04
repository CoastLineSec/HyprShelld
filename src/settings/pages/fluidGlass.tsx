import Adw from "gi://Adw?version=1"
import Gtk from "gi://Gtk?version=4.0"

import { configurationStore } from "../store.ts"
import { writingPage } from "./writingPage.ts"

// Fluid Glass — the material, and which surfaces use it.
//
// The material's own controls and the per-surface choices are drill-in pages;
// this landing page carries only what applies to the whole feature.
export function buildFluidGlassPage(): Gtk.Widget {
  const store = configurationStore()
  const { widget, page, change, start } = writingPage()

  const group = new Adw.PreferencesGroup({
    title: "Fluid Glass",
    description:
      "Shell panels use the compositor's glass material when both the global integration and Theme surface policy allow it. Otherwise they use the neutral material.",
  })
  const enabled = new Adw.SwitchRow({
    title: "Fluid Glass",
    subtitle: "Draw shell panels with the glass material",
  })
  group.add(enabled)
  page.add(group)

  enabled.connect("notify::active", () => {
    change(["fluidGlass", "enabled"], enabled.get_active())
  })

  start(() => {
    enabled.set_active(store.effectiveValue(["fluidGlass", "enabled"]) === true)
  })

  return widget
}
