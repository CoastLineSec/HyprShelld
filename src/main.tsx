import { exit, programArgs } from "system"

import { HyprShelldApplication } from "./application/HyprShelldApplication.ts"
import { routeRequest } from "./application/requests.ts"
import { launchSettings } from "./settings/launch.ts"

// Settings is answered before the application registers its bus name, so
// `hyprshelld settings` never starts the shell and never needs a running one. Every
// other command goes through the application, which either serves it locally
// or forwards it to the running shell.
if (programArgs[0] === "settings") {
  const result = routeRequest(["settings"], {})
  const launched = launchSettings()
  if (!launched.ok) {
    printerr(`hyprshelld: settings could not be started: ${launched.error}`)
    exit(1)
  }
  print(result.response)
  exit(result.exitCode)
}

const application = new HyprShelldApplication()
exit(await application.runAsync(programArgs))
