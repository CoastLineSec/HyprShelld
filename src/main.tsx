import { exit, programArgs } from "system"

import { HgsApplication } from "./application/HgsApplication"

const application = new HgsApplication()
exit(await application.runAsync(programArgs))
