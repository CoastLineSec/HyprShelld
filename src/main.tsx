import { exit, programArgs } from "system"

import { HgsApplication } from "./application/HgsApplication.ts"
import { routeRequest } from "./application/requests.ts"
import { launchSettings } from "./settings/launch.ts"

// Settings is answered before the application registers its bus name, so
// `hgs settings` never starts the shell and never needs a running one. Every
// other command goes through the application, which either serves it locally
// or forwards it to the running shell.
if (programArgs[0] === "settings") {
  const result = routeRequest(["settings"], {})
  const launched = launchSettings()
  if (!launched.ok) {
    printerr(`hgs: settings could not be started: ${launched.error}`)
    exit(1)
  }
  print(result.response)
  exit(result.exitCode)
}

const application = new HgsApplication()
exit(await application.runAsync(programArgs))
