import { exit, programArgs } from "system"

import { HgsApplication } from "./application/HgsApplication"
import stylesheet from "./styles/foundation.css"

const application = new HgsApplication(stylesheet)
exit(await application.runAsync(programArgs))
