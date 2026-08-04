import Adw from "gi://Adw?version=1"
import Gtk from "gi://Gtk?version=4.0"

import { readShellStatus, type ShellStatus } from "../shellStatus.ts"
import { configurationStore } from "../store.ts"
import { writingPage } from "./writingPage.ts"

const DIAGNOSTIC_LEVELS = ["debug", "info", "warning", "error"] as const
const DIAGNOSTIC_LEVEL_LABELS = [
  "Everything",
  "Normal",
  "Warnings and errors",
  "Errors only",
]

function row(title: string, subtitle: string): Adw.ActionRow {
  return new Adw.ActionRow({ title, subtitle, selectable: false })
}

function shellGroup(status: ShellStatus): Adw.PreferencesGroup {
  const group = new Adw.PreferencesGroup({ title: "Shell" })

  if (status.kind === "not-running") {
    group.add(
      row("Not running", "Start it with: systemctl --user start hyprshelld.service"),
    )
    return group
  }
  if (status.kind === "unavailable") {
    group.add(row("Not responding", status.reason))
    return group
  }

  const result = status.status
  const configuration = result.configuration
  const dash = result.components.find(({ id }) => id === "dash")

  group.add(row("Application", result.applicationId))
  group.add(
    row(
      "Configuration",
      `${configuration.validity ?? "unknown"} — ${configuration.path ?? "no path"}`,
    ),
  )
  if (dash) {
    const generations =
      dash.desiredConfigurationGeneration ===
      dash.appliedConfigurationGeneration
        ? `configuration ${dash.appliedConfigurationGeneration} applied`
        : `configuration ${dash.appliedConfigurationGeneration}/${dash.desiredConfigurationGeneration} applied`
    group.add(
      row(
        "Dash component",
        `${dash.state} — ${generations}${
          dash.restarts > 0
            ? ` — restarted ${dash.restarts} time${dash.restarts === 1 ? "" : "s"}`
            : ""
        }${dash.lastFailureCode ? ` — ${dash.lastFailureCode}` : ""}`,
      ),
    )
  } else {
    group.add(row("Dash component", "Not registered"))
  }
  return group
}

function panelsGroup(status: ShellStatus): Adw.PreferencesGroup | null {
  if (status.kind !== "running") return null
  const outputs = status.status.bars.outputs

  // GJS rejects an explicit undefined in a property initializer, so an absent
  // description has to be an absent key.
  const group = new Adw.PreferencesGroup({ title: "Panels" })
  if (outputs.length === 0) group.set_description("No panel is on screen.")
  for (const output of outputs) {
    group.add(
      row(
        output.connector,
        `${output.presentation} — ${output.attachment}`,
      ),
    )
  }
  return group
}

function glassGroup(status: ShellStatus): Adw.PreferencesGroup | null {
  if (status.kind !== "running") return null
  const glass = status.status.fluidGlass

  const group = new Adw.PreferencesGroup({ title: "Fluid Glass" })
  group.add(
    row(
      glass.configured ? "Enabled" : "Disabled",
      glass.configured
        ? glass.drawingOutputs.length > 0
          ? `drawing on ${glass.drawingOutputs.join(", ")}`
          : "no output drawing — panels stay neutral"
        : "Panels use the neutral material.",
    ),
  )
  if (glass.configured) {
    group.add(
      row(
        "Renderer",
        glass.rendererReady
          ? `ready — ${glass.phase}`
          : `not ready — ${glass.lastErrorCode ?? glass.phase}`,
      ),
    )
  }
  return group
}

// Diagnostics — what the shell is doing right now, and how much it records.
//
// Status is read once when the page is built. It describes a live shell, so it
// is a snapshot rather than a subscription; navigating back here builds the
// page again and reads it again.
export function buildDiagnosticsPage(): Gtk.Widget {
  const store = configurationStore()
  const { widget, page, change, start } = writingPage()

  const logging = new Adw.PreferencesGroup({
    title: "Logging",
    description: "How much the shell writes to the session journal.",
  })
  const level = new Adw.ComboRow({
    title: "Log Detail",
    model: Gtk.StringList.new(DIAGNOSTIC_LEVEL_LABELS),
  })
  logging.add(level)
  page.add(logging)

  level.connect("notify::selected", () => {
    const selected = DIAGNOSTIC_LEVELS[level.get_selected()]
    if (selected === undefined) return
    change(["diagnostics", "level"], selected)
  })

  start(() => {
    const current = store.effectiveValue(["diagnostics", "level"])
    const index = DIAGNOSTIC_LEVELS.indexOf(
      current as (typeof DIAGNOSTIC_LEVELS)[number],
    )
    level.set_selected(index < 0 ? 0 : index)
  })

  readShellStatus()
    .then((status) => {
      for (const group of [
        shellGroup(status),
        panelsGroup(status),
        glassGroup(status),
      ]) {
        if (group) page.add(group)
      }
    })
    .catch((error: unknown) => {
      // A page that cannot load says so. Swallowing this leaves an empty pane,
      // which is the failure the registry validator exists to avoid.
      const failure = new Adw.PreferencesGroup({ title: "Shell" })
      failure.add(
        row(
          "Status could not be read",
          error instanceof Error ? error.message : String(error),
        ),
      )
      page.add(failure)
    })

  return widget
}
