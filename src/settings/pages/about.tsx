import Adw from "gi://Adw?version=1"
import Gtk from "gi://Gtk?version=4.0"

import { readShellStatus } from "../shellStatus.ts"

function row(title: string, subtitle: string): Adw.ActionRow {
  return new Adw.ActionRow({ title, subtitle, selectable: false })
}

export function buildAboutPage(): Gtk.Widget {
  const page = new Adw.PreferencesPage()

  const about = new Adw.PreferencesGroup({ title: "HyprGlassShell" })
  about.add(
    row(
      "A Hyprland desktop shell",
      "Panels, compositor glass, and the settings that drive them.",
    ),
  )
  page.add(about)

  const paths = new Adw.PreferencesGroup({
    title: "Locations",
    description: "Where HyprGlassShell reads and writes.",
  })
  // Rows exist immediately with honest placeholders; the shell's answer
  // updates them. Appending rows from an unawaited promise left the page
  // empty forever when the probe failed.
  const configuration = row("Configuration", "Asking the shell…")
  paths.add(configuration)
  paths.add(row("Documentation", "docs/wiki in the repository"))
  page.add(paths)

  const application = new Adw.PreferencesGroup({ title: "Application" })
  const identity = row("Application ID", "Asking the shell…")
  application.add(identity)
  page.add(application)

  void readShellStatus()
    .then((status) => {
      if (page.get_root() === null && configuration.get_root() === null) {
        return
      }
      configuration.set_subtitle(
        status.kind === "running"
          ? status.status.configuration.path ?? "built-in defaults"
          : "Only known while the shell is running.",
      )
      identity.set_subtitle(
        status.kind === "running"
          ? status.status.applicationId
          : "Only known while the shell is running.",
      )
    })
    .catch(() => {
      configuration.set_subtitle("The shell could not be asked.")
      identity.set_subtitle("The shell could not be asked.")
    })

  return page
}
