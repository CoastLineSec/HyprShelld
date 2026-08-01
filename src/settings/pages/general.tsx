import Adw from "gi://Adw?version=1"
import Gtk from "gi://Gtk?version=4.0"

import type { ConfigPath } from "../../config/document.ts"
import type { SettingChangeOutcome } from "../ConfigurationStore.ts"
import { configurationStore } from "../store.ts"

const DIAGNOSTIC_LEVELS = ["debug", "info", "warning", "error"] as const
const DIAGNOSTIC_LEVEL_LABELS = [
  "Everything",
  "Normal",
  "Warnings and errors",
  "Errors only",
]

/**
 * What to tell a reader about a change that did not save.
 *
 * A control that silently springs back is the failure this reports around: the
 * value on screen must always be the value in the file, so a refused write
 * reverts the control and says why.
 */
function failureText(outcome: SettingChangeOutcome): string | null {
  switch (outcome.kind) {
    case "rejected":
      return outcome.messages.length > 0
        ? `Not saved — the shell would reject this configuration. ${outcome.messages[0]}`
        : "Not saved — the shell would reject this configuration."
    case "stale":
      return "Not saved — the configuration file changed outside Settings. The current value is shown."
    case "failed":
      return `Not saved — ${outcome.message}`
    case "saved":
      if (outcome.reload.kind === "shell-not-running") {
        return "Saved. No shell is running, so nothing changed on screen."
      }
      if (outcome.reload.kind === "failed") {
        return `Saved, but the shell did not reload — ${outcome.reload.reason}`
      }
      return outcome.versionUpgraded
        ? "Saved. The configuration file was upgraded to version 2."
        : null
    default:
      return null
  }
}

export function buildGeneralPage(): Gtk.Widget {
  const store = configurationStore()

  const banner = new Adw.Banner({ revealed: false })
  const page = new Adw.PreferencesPage()

  const container = new Gtk.Box({ orientation: Gtk.Orientation.VERTICAL })
  container.append(banner)
  container.append(page)
  page.set_vexpand(true)

  const report = (outcome: SettingChangeOutcome): void => {
    const text = failureText(outcome)
    if (text === null) {
      banner.set_revealed(false)
      return
    }
    banner.set_title(text)
    banner.set_revealed(true)
  }

  const appearance = new Adw.PreferencesGroup({
    title: "Appearance",
    description: "Panels fall back to a neutral material when Fluid Glass is off.",
  })
  const glass = new Adw.SwitchRow({
    title: "Fluid Glass",
    subtitle: "Draw shell panels with the compositor's glass material",
  })
  appearance.add(glass)

  const diagnostics = new Adw.PreferencesGroup({
    title: "Diagnostics",
    description: "How much the shell writes to the session journal.",
  })
  const level = new Adw.ComboRow({
    title: "Log detail",
    model: Gtk.StringList.new(DIAGNOSTIC_LEVEL_LABELS),
  })
  diagnostics.add(level)

  page.add(appearance)
  page.add(diagnostics)

  // Set while a control is being brought back in line with the file, so the
  // handler does not treat that correction as a new edit and write it back.
  let settling = false
  const settle = (apply: () => void): void => {
    settling = true
    try {
      apply()
    } finally {
      settling = false
    }
  }

  const show = (): void => {
    settle(() => {
      glass.set_active(store.effectiveValue(["fluidGlass", "enabled"]) === true)
      const current = store.effectiveValue(["diagnostics", "level"])
      const index = DIAGNOSTIC_LEVELS.indexOf(
        current as (typeof DIAGNOSTIC_LEVELS)[number],
      )
      level.set_selected(index < 0 ? 0 : index)
    })
  }

  const change = (path: ConfigPath, value: unknown): void => {
    if (settling) return
    void store
      .change([{ path, value }])
      .then((outcome) => {
        report(outcome)
        // Reverts a refused change, and picks up a file that moved underneath.
        if (outcome.kind !== "saved") show()
      })
      .catch((error: unknown) => {
        report({
          kind: "failed",
          message: error instanceof Error ? error.message : String(error),
        })
        show()
      })
  }

  glass.connect("notify::active", () => {
    change(["fluidGlass", "enabled"], glass.get_active())
  })
  level.connect("notify::selected", () => {
    const selected = DIAGNOSTIC_LEVELS[level.get_selected()]
    if (selected === undefined) return
    change(["diagnostics", "level"], selected)
  })

  store
    .load()
    .then(show)
    .catch((error: unknown) => {
      report({
        kind: "failed",
        message: error instanceof Error ? error.message : String(error),
      })
    })

  return container
}
