import Adw from "gi://Adw?version=1"
import GLib from "gi://GLib?version=2.0"
import Gtk from "gi://Gtk?version=4.0"

import { pageById } from "../registry.ts"
import { readShellStatus, type ShellStatus } from "../shellStatus.ts"
import { configurationStore } from "../store.ts"
import { themedImage } from "../icons.ts"
import { SETTINGS_PAGES } from "./descriptors.ts"

export type HomeNavigate = (pageId: string) => void

function navigationRow(
  title: string,
  subtitle: string,
  iconName: string,
  activate: () => void,
): Adw.ActionRow {
  const row = new Adw.ActionRow({ title, subtitle, activatable: true })
  row.add_prefix(themedImage(iconName))
  row.add_suffix(themedImage("go-next-symbolic"))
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

  const result = status.status
  // `count` is on-screen panel instances (one panel definition fans out to
  // one instance per monitor), which is what a user sees as "panels".
  const panels = result.bars.count
  const dash = result.components.find(({ id }) => id === "dash")
  const restarts = dash?.restarts ?? 0

  const detail =
    restarts > 0
      ? `${panels} panel${panels === 1 ? "" : "s"} — Dash restarted ${restarts} time${
          restarts === 1 ? "" : "s"
        }`
      : dash?.state === "operational"
        ? `${panels} panel${panels === 1 ? "" : "s"} on screen`
        : `Dash component ${dash?.state ?? "unavailable"}`
  return {
    title:
      dash?.state === "operational"
        ? "Everything is running"
        : "Shell needs attention",
    detail,
  }
}

function displaysDetail(status: ShellStatus): string {
  if (status.kind !== "running") return "Connected monitors and their layout"
  const outputs = status.status.bars.outputs
  const monitors = [...new Set(outputs.map((output) => output.connector))]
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

  // A shortcut to a page that is not built yet must say so rather than
  // opening an empty placeholder.
  const shortcutRow = (
    title: string,
    subtitle: string,
    iconName: string,
    pageId: string,
  ): Adw.ActionRow => {
    const row = navigationRow(title, subtitle, iconName, () =>
      navigate(pageId),
    )
    if (pageById(SETTINGS_PAGES, pageId)?.status !== "ready") {
      row.set_sensitive(false)
      row.set_subtitle("Coming soon")
    }
    return row
  }

  const shortcuts = new Adw.PreferencesGroup({ title: "Jump To" })
  // Held as references: walking the widget tree back out of an
  // Adw.PreferencesGroup by display title broke on the first retitle.
  const glassRow = shortcutRow(
    "Fluid Glass",
    "Checking…",
    "weather-clear-symbolic",
    "fluid-glass",
  )
  const displaysRow = shortcutRow(
    "Displays",
    "Connected monitors and their layout",
    "preferences-desktop-display-symbolic",
    "displays",
  )
  shortcuts.add(glassRow)
  shortcuts.add(displaysRow)
  shortcuts.add(shortcutRow(
    "Appearance",
    "Theme, accent, fonts and cursor",
    "preferences-desktop-appearance-symbolic",
    "appearance",
  ))
  shortcuts.add(shortcutRow(
    "Diagnostics",
    "What the shell is doing right now",
    "applications-utilities-symbolic",
    "advanced/diagnostics",
  ))
  page.add(shortcuts)

  const refresh = (): void => {
    void Promise.all([readShellStatus(), store.load()])
      .then(([shell]) => {
        // The page may have been torn down with its window while the shell
        // answered; a dead row must not be written to.
        if (summary.get_root() === null && page.get_root() === null) return
        const { title, detail } = shellSummary(shell)
        summary.set_title(title)
        summary.set_subtitle(detail)
        if (displaysRow.get_sensitive()) {
          displaysRow.set_subtitle(displaysDetail(shell))
        }
        if (glassRow.get_sensitive()) {
          glassRow.set_subtitle(
            store.effectiveValue(["fluidGlass", "enabled"]) === true
              ? "On"
              : "Off — panels use the neutral material",
          )
        }
      })
      .catch((error: unknown) => {
        if (summary.get_root() === null && page.get_root() === null) return
        summary.set_title("Status could not be read")
        summary.set_subtitle(
          error instanceof Error ? error.message : String(error),
        )
      })
  }

  GLib.idle_add(GLib.PRIORITY_DEFAULT_IDLE, () => {
    refresh()
    return GLib.SOURCE_REMOVE
  })

  return page
}
