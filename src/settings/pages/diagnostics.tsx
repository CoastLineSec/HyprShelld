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
      row("Not running", "Start it with: systemctl --user start hgs.service"),
    )
    return group
  }
  if (status.kind === "unavailable") {
    group.add(row("Not responding", status.reason))
    return group
  }

  const result = status.status as Record<string, any>
  const configuration = result.configuration ?? {}
  const surfaces = result.surfaceProcess ?? {}

  group.add(row("Running", String(result.applicationId ?? "unknown")))
  group.add(
    row(
      "Configuration",
      `${configuration.validity ?? "unknown"} — ${configuration.path ?? "no path"}`,
    ),
  )
  group.add(
    row(
      "Surfaces process",
      surfaces.restarts > 0
        ? `${surfaces.state} — restarted ${surfaces.restarts} time${
            surfaces.restarts === 1 ? "" : "s"
          }`
        : String(surfaces.state ?? "unknown"),
    ),
  )
  return group
}

function panelsGroup(status: ShellStatus): Adw.PreferencesGroup | null {
  if (status.kind !== "running") return null
  const result = status.status as Record<string, any>
  const outputs: any[] = result.bars?.outputs ?? []

  // GJS rejects an explicit undefined in a property initializer, so an absent
  // description has to be an absent key.
  const group = new Adw.PreferencesGroup({ title: "Panels" })
  if (outputs.length === 0) group.set_description("No panel is on screen.")
  for (const output of outputs) {
    group.add(
      row(
        String(output.monitor ?? "unknown"),
        `${output.presentation ?? "unknown"} — ${output.attachment ?? "unknown"}`,
      ),
    )
  }
  return group
}

function glassGroup(status: ShellStatus): Adw.PreferencesGroup | null {
  if (status.kind !== "running") return null
  const result = status.status as Record<string, any>
  const glass = result.fluidGlass ?? {}

  const group = new Adw.PreferencesGroup({ title: "Fluid Glass" })
  group.add(
    row(
      glass.configured ? "Enabled" : "Disabled",
      glass.configured
        ? `${glass.drawnTargets ?? 0} of ${glass.desiredTargets ?? 0} drawn`
        : "Panels use the neutral material.",
    ),
  )
  if (glass.configured) {
    group.add(
      row(
        "Renderer",
        glass.rendererReady
          ? `ready — ${glass.phase ?? "unknown"}`
          : `not ready — ${glass.lastErrorCode ?? glass.phase ?? "unknown"}`,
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
