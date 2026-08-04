import GLib from "gi://GLib?version=2.0"

import { GioConfigFileSystem } from "../config/GioConfigFileSystem.ts"
import { selectConfigPath } from "../config/paths.ts"
import { DiagnosticService } from "../diagnostics/DiagnosticService.ts"
import { ConfigurationStore, type ReloadOutcome } from "./ConfigurationStore.ts"
import { runShellCommand } from "./shellClient.ts"

let store: ConfigurationStore | null = null
const diagnostics = new DiagnosticService()

async function requestReload(): Promise<ReloadOutcome> {
  const outcome = await runShellCommand(["reload"])
  if (outcome.kind === "ok") return { kind: "requested" }
  if (outcome.kind === "not-running") return { kind: "shell-not-running" }
  return { kind: "failed", reason: outcome.reason }
}

/**
 * The one configuration store for this Settings process.
 *
 * A single instance matters: it serialises writes and holds the file text that
 * later writes are checked against, so two pages editing different settings
 * cannot overwrite one another.
 */
export function configurationStore(): ConfigurationStore {
  store ??= new ConfigurationStore({
    path: selectConfigPath(
      {
        XDG_CONFIG_HOME: GLib.getenv("XDG_CONFIG_HOME") ?? undefined,
        HOME: GLib.getenv("HOME") ?? undefined,
      },
      (path) => GLib.file_test(path, GLib.FileTest.EXISTS),
    ),
    fileSystem: new GioConfigFileSystem(),
    diagnostics,
    requestReload,
    // Settings logs at the level the user configured, exactly like the
    // shell, instead of a level fixed at construction.
    loaded: (result) => {
      diagnostics.setMinimumLevel(result.effective.diagnostics.level)
    },
  })
  return store
}
