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
  page.add(paths)

  void readShellStatus().then((status) => {
    paths.add(
      row(
        "Configuration",
        status.kind === "running"
          ? String(
              (status.status as Record<string, any>).configuration?.path ??
                "unknown",
            )
          : "Only known while the shell is running.",
      ),
    )
    paths.add(row("Documentation", "docs/wiki in the repository"))
  })

  return page
}
