import { exit, programArgs } from "system"

import { HyprShelldApplication } from "./application/HyprShelldApplication.ts"
import { runDaemonCommand } from "./application/controlClient.ts"
import { launchSettings } from "./settings/launch.ts"

// Commands are D-Bus clients, never secondary Gio.Application instances. The
// NO_AUTO_START control call therefore cannot boot the daemon as a side effect.
// A bare invocation remains the one and only daemon-start path.
if (programArgs[0] === "settings") {
  const launched = launchSettings()
  if (!launched.ok) {
    print(JSON.stringify({
      ok: false,
      error: {
        code: "settings-launch-failed",
        message: launched.error ?? "HyprShelld Settings could not be started",
      },
    }))
    exit(1)
  }
  print(JSON.stringify({ ok: true, result: { opening: "settings" } }))
  exit(0)
}

if (programArgs.length > 0) {
  const outcome = await runDaemonCommand(programArgs)
  if (outcome.kind === "ok") {
    print(JSON.stringify({ ok: true, result: outcome.result }))
    exit(0)
  }
  if (outcome.kind === "not-running") {
    print(JSON.stringify({
      ok: false,
      error: {
        code: "shell-not-running",
        message: "No HyprShelld instance is running",
      },
    }))
    exit(3)
  }
  print(JSON.stringify({
    ok: false,
    error: { code: outcome.code, message: outcome.reason },
  }))
  exit(outcome.exitCode)
}

const application = new HyprShelldApplication()
exit(await application.runAsync(programArgs))
