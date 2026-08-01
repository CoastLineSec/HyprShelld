import Adw from "gi://Adw?version=1"
import GLib from "gi://GLib?version=2.0"
import Gtk from "gi://Gtk?version=4.0"

import { readShellStatus, type ShellStatus } from "../shellStatus.ts"
import { configurationStore } from "../store.ts"

export type HomeNavigate = (pageId: string) => void

function navigationRow(
  title: string,
  subtitle: string,
  iconName: string,
  activate: () => void,
): Adw.ActionRow {
  const row = new Adw.ActionRow({ title, subtitle, activatable: true })
  row.add_prefix(new Gtk.Image({ iconName }))
  row.add_suffix(new Gtk.Image({ iconName: "go-next-symbolic" }))
  row.connect("activated", activate)
  return row
}

function statusRow(title: string, subtitle: string): Adw.ActionRow {
  return new Adw.ActionRow({ title, subtitle, selectable: false })
}

/** One line describing the shell, whatever state it is in. */
function shellSummary(status: ShellStatus): { title: string; detail: string } {
  if (status.kind === "not-running") {
    return {
      title: "Shell not running",
      detail: "Settings still works; changes apply when the shell starts.",
    }
  }
  if (status.kind === "unavailable") {
    return { title: "Shell not responding", detail: status.reason }
  }

  const result = status.status as Record<string, any>
  const surfaces = result.surfaceProcess ?? {}
  const bars = result.bars ?? {}
  const panels = bars.count ?? 0
  const restarts = surfaces.restarts ?? 0

  const detail =
    restarts > 0
      ? `${panels} panel${panels === 1 ? "" : "s"} — surfaces restarted ${restarts} time${
          restarts === 1 ? "" : "s"
        }`
      : `${panels} panel${panels === 1 ? "" : "s"} on screen`
  return { title: "Everything is running", detail }
}

function displaysDetail(status: ShellStatus): string {
  if (status.kind !== "running") return "Connected monitors and their layout"
  const result = status.status as Record<string, any>
  const outputs: any[] = result.bars?.outputs ?? []
  const monitors = [...new Set(outputs.map((output) => String(output.monitor)))]
  if (monitors.length === 0) return "Connected monitors and their layout"
  return monitors.join(", ")
}

// Home — the desktop at a glance.
//
// Not a settings page. It answers "is anything wrong?" and "where do I go?",
// which is what a reader opening Settings for the first time actually needs.
// Every row here is a shortcut to a page that owns the setting; Home owns
// nothing itself, so there is no second source of truth to keep in step.
export function buildHomePage(navigate: HomeNavigate): Gtk.Widget {
  const store = configurationStore()
  const page = new Adw.PreferencesPage()

  const status = new Adw.PreferencesGroup()
  const summary = statusRow("Checking the shell…", "")
  status.add(summary)
  page.add(status)

  const shortcuts = new Adw.PreferencesGroup({ title: "Jump To" })
  shortcuts.add(
    navigationRow(
      "Fluid Glass",
      "Checking…",
      "weather-clear-symbolic",
      () => navigate("fluid-glass"),
    ),
  )
  shortcuts.add(
    navigationRow(
      "Displays",
      "Connected monitors and their layout",
      "preferences-desktop-display-symbolic",
      () => navigate("displays"),
    ),
  )
  shortcuts.add(
    navigationRow(
      "Appearance",
      "Theme, accent, fonts and cursor",
      "preferences-desktop-appearance-symbolic",
      () => navigate("appearance"),
    ),
  )
  shortcuts.add(
    navigationRow(
      "Diagnostics",
      "What the shell is doing right now",
      "applications-utilities-symbolic",
      () => navigate("advanced/diagnostics"),
    ),
  )
  page.add(shortcuts)

  // Rows are found by title rather than held as references, because
  // Adw.PreferencesGroup does not hand back what it was given.
  const rowsByTitle = new Map<string, Adw.ActionRow>()
  const collect = (widget: Gtk.Widget | null): void => {
    for (let child = widget?.get_first_child() ?? null; child; child = child.get_next_sibling()) {
      if (child instanceof Adw.ActionRow) rowsByTitle.set(child.get_title(), child)
      collect(child)
    }
  }

  const refresh = (): void => {
    collect(shortcuts)
    const displays = rowsByTitle.get("Displays")
    const glass = rowsByTitle.get("Fluid Glass")

    void Promise.all([readShellStatus(), store.load()])
      .then(([shell]) => {
        const { title, detail } = shellSummary(shell)
        summary.set_title(title)
        summary.set_subtitle(detail)
        displays?.set_subtitle(displaysDetail(shell))
        glass?.set_subtitle(
          store.effectiveValue(["fluidGlass", "enabled"]) === true
            ? "On"
            : "Off — panels use the neutral material",
        )
      })
      .catch((error: unknown) => {
        summary.set_title("Status could not be read")
        summary.set_subtitle(
          error instanceof Error ? error.message : String(error),
        )
      })
  }

  // The rows exist only once the group has been added to a realised page.
  GLib.idle_add(GLib.PRIORITY_DEFAULT_IDLE, () => {
    refresh()
    return GLib.SOURCE_REMOVE
  })

  return page
}
