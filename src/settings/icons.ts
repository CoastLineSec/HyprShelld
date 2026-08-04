import Gdk from "gi://Gdk?version=4.0"
import Gtk from "gi://Gtk?version=4.0"

const SEMANTIC_FALLBACKS: Readonly<Record<string, readonly string[]>> =
  Object.freeze({
    "focus-top-bar-symbolic": Object.freeze([
      "panel-symbolic",
      "panel",
      "preferences-ubuntu-panel-symbolic",
      "preferences-ubuntu-panel",
      "view-app-grid-symbolic",
      "view-app-grid",
      "applications-system-symbolic",
      "applications-system",
    ]),
    "focus-windows-symbolic": Object.freeze([
      "preferences-system-windows-symbolic",
      "preferences-system-windows",
      "window-symbolic",
      "window",
      "applications-system-symbolic",
      "applications-system",
    ]),
    "night-light-symbolic": Object.freeze([
      "preferences-desktop-display-nightcolor",
      "display-brightness-symbolic",
    ]),
    "preferences-desktop-appearance-symbolic": Object.freeze([
      "preferences-desktop-appearance",
      "appearance",
      "preferences-desktop-theme-symbolic",
      "preferences-desktop-theme",
      "preferences-desktop-color-symbolic",
      "preferences-desktop-color",
      "applications-graphics-symbolic",
      "applications-graphics",
    ]),
    "preferences-desktop-apps-symbolic": Object.freeze([
      "view-app-grid-symbolic",
    ]),
    "preferences-desktop-multitasking-symbolic": Object.freeze([
      "multitasking-view",
      "view-grid-symbolic",
    ]),
    "view-list-bullet-symbolic": Object.freeze([
      "view-list-symbolic",
      "view-list-details-symbolic",
    ]),
    "sidebar-show-symbolic": Object.freeze([
      "view-sidebar-symbolic",
      "sidebar-show",
      "view-sidebar",
    ]),
  })

const GENERIC_FALLBACKS = Object.freeze([
  "preferences-system-symbolic",
  "preferences-system",
  "applications-system-symbolic",
  "applications-system",
  "application-x-executable-symbolic",
  "application-x-executable",
])

function candidatesFor(preferred: string): readonly string[] {
  const withoutSymbolic = preferred.endsWith("-symbolic")
    ? preferred.slice(0, -"-symbolic".length)
    : preferred
  return Object.freeze([
    ...new Set([
      preferred,
      withoutSymbolic,
      ...(SEMANTIC_FALLBACKS[preferred] ?? []),
      ...GENERIC_FALLBACKS,
    ]),
  ])
}

function resolveIconName(theme: Gtk.IconTheme, preferred: string): string {
  return candidatesFor(preferred).find((name) => theme.has_icon(name)) ?? preferred
}

/** Resolve semantic intent through the icon theme selected by the user. */
export function themedIconName(preferred: string): string {
  const display = Gdk.Display.get_default()
  if (!display) return preferred
  return resolveIconName(Gtk.IconTheme.get_for_display(display), preferred)
}

export function themedImage(preferred: string): Gtk.Image {
  const image = new Gtk.Image()
  const display = Gdk.Display.get_default()
  if (!display) {
    image.set_from_icon_name(preferred)
    return image
  }

  const theme = Gtk.IconTheme.get_for_display(display)
  const refresh = (): void =>
    image.set_from_icon_name(resolveIconName(theme, preferred))
  refresh()

  const changed = theme.connect("changed", refresh)
  image.connect("destroy", () => theme.disconnect(changed))
  return image
}
