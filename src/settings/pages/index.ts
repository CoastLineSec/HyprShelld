import type Gtk from "gi://Gtk?version=4.0"

import { buildAboutPage } from "./about.tsx"
import { buildDashPanelPage } from "./dashPanel.tsx"
import { buildDiagnosticsPage } from "./diagnostics.tsx"
import { buildFluidGlassPage } from "./fluidGlass.tsx"
import { buildColorsPage } from "./colors.tsx"
import { buildHomePage, type HomeNavigate } from "./home.tsx"
import { buildThemesPage } from "./themes.tsx"

export { SETTINGS_GROUPS, SETTINGS_PAGES } from "./descriptors.ts"

/**
 * What a page factory is given.
 *
 * `navigate` exists because a page may point at another page — Home is a set of
 * shortcuts, and a landing page lists its drill-ins. A page never renders
 * another page itself; it asks the window to.
 */
export interface PageContext {
  readonly navigate: (pageId: string) => void
}

const FACTORIES: Readonly<
  Record<string, (context: PageContext) => Gtk.Widget>
> = Object.freeze({
  home: ({ navigate }) => buildHomePage(navigate as HomeNavigate),
  "dash-panel": () => buildDashPanelPage(),
  colors: () => buildColorsPage(),
  themes: () => buildThemesPage(),
  "fluid-glass": () => buildFluidGlassPage(),
  "advanced/diagnostics": () => buildDiagnosticsPage(),
  about: () => buildAboutPage(),
})

/** Whether a page has a view. Used to validate that every ready page renders. */
export function hasPage(id: string): boolean {
  return Object.hasOwn(FACTORIES, id)
}

export function buildPage(id: string, context: PageContext): Gtk.Widget | null {
  const factory = FACTORIES[id]
  return factory ? factory(context) : null
}
