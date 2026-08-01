import type Gtk from "gi://Gtk?version=4.0"

import { buildAboutPage } from "./about"
import { buildGeneralPage } from "./general"
import { buildOverviewPage } from "./overview"

export { SETTINGS_GROUPS, SETTINGS_PAGES } from "./descriptors.ts"

const FACTORIES: Readonly<Record<string, () => Gtk.Widget>> = Object.freeze({
  overview: buildOverviewPage,
  general: buildGeneralPage,
  about: buildAboutPage,
})

export function buildPage(id: string): Gtk.Widget | null {
  const factory = FACTORIES[id]
  return factory ? factory() : null
}
