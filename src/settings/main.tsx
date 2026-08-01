import Adw from "gi://Adw?version=1"
import { exit, programArgs } from "system"

import { SettingsApplication } from "./SettingsApplication.ts"

// This project does not use AGS's App singleton, which would otherwise have
// initialised libadwaita for us.
Adw.init()

const application = new SettingsApplication()
exit(await application.runAsync(programArgs))
