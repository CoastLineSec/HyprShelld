import Adw from "gi://Adw?version=1"
import Gtk from "gi://Gtk?version=4.0"

const DEFAULT_WIDTH = 960
const DEFAULT_HEIGHT = 640
const MINIMUM_WIDTH = 600
const MINIMUM_HEIGHT = 400

export interface SettingsWindowOptions {
  readonly application: Adw.Application
}

// The Settings window.
//
// Deliberately empty. This slice exists to establish that HGS can ship and run
// a real application — launchable, single-instance, installable — and an empty
// window states that honestly. Navigation and pages arrive with the settings
// they exist to present, not before.
//
// Stock libadwaita appearance: the window follows the user's GTK theme, colour
// scheme, icon theme, font and scaling with no HGS overrides. The HGS theme
// layer that Modes 1 and 2 need does not exist yet, and inventing colours here
// would be a third source of truth to unpick later.
export function createSettingsWindow(
  options: SettingsWindowOptions,
): Adw.ApplicationWindow {
  const window = new Adw.ApplicationWindow({
    application: options.application,
    title: "HyprGlassShell Settings",
    defaultWidth: DEFAULT_WIDTH,
    defaultHeight: DEFAULT_HEIGHT,
  })
  window.set_size_request(MINIMUM_WIDTH, MINIMUM_HEIGHT)

  const header = new Adw.HeaderBar()
  const content = new Adw.StatusPage({
    title: "Settings",
    description: "Nothing is configurable here yet.",
    iconName: "preferences-system-symbolic",
    vexpand: true,
  })

  const layout = new Gtk.Box({ orientation: Gtk.Orientation.VERTICAL })
  layout.append(header)
  layout.append(content)
  window.set_content(layout)

  return window
}
