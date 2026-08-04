import Adw from "gi://Adw?version=1"
import Gio from "gi://Gio?version=2.0"
import GLib from "gi://GLib?version=2.0"
import GLibUnix from "gi://GLibUnix?version=2.0"
import GObject from "gi://GObject?version=2.0"

import {
  armShellClientCancellable,
  cancelShellClient,
} from "./shellClient.ts"
import { createSettingsWindow } from "./SettingsWindow.tsx"

export const SETTINGS_APPLICATION_ID = "io.github.coastlinesec.hyprshelld.Settings"

const SIGINT = 2
const SIGTERM = 15

// HyprShelld Settings.
//
// Independent of the shell on purpose. Settings writes the configuration that
// decides whether the shell starts, so it has to survive a shell that will not
// boot — otherwise recovering a bad value means editing JSON in a TTY. It also
// configures things that exist without HyprShelld at all: the Hyprland configuration,
// the greeter, system backends.
//
// It is not an enhancement, has no type id, and cannot be disabled.
export const SettingsApplication = GObject.registerClass(
  class SettingsApplication extends Adw.Application {
    private window: Adw.ApplicationWindow | null = null
    private readonly signalSources = new Set<number>()

    constructor() {
      super({
        applicationId: SETTINGS_APPLICATION_ID,
        flags: Gio.ApplicationFlags.HANDLES_COMMAND_LINE,
      })
      this.connect("shutdown", () => this.teardown())
      this.watchSignal(SIGINT)
      this.watchSignal(SIGTERM)
    }

    vfunc_activate(): void {
      // A second invocation is forwarded here by GIO rather than starting a
      // second process, so presenting the existing window is what makes
      // `hyprshelld settings` focus rather than duplicate.
      if (!this.window) {
        armShellClientCancellable()
        this.window = createSettingsWindow({ application: this })
        this.window.connect("close-request", () => {
          // In-flight shell commands must not land on a closed window, and
          // the window itself must be destroyed rather than merely hidden.
          cancelShellClient()
          this.window?.destroy()
          this.window = null
          return true
        })
      }
      this.window.present()
    }

    vfunc_command_line(commandLine: Gio.ApplicationCommandLine): number {
      // Settings takes no arguments. Accepting and ignoring them would make
      // a typo look like it worked.
      const args = commandLine.get_arguments()
      if (args.length > 0) {
        commandLine.printerr_literal(
          `hyprshelld-settings takes no arguments (got: ${args.join(" ")})\n`,
        )
        commandLine.set_exit_status(2)
        commandLine.done()
        return 2
      }
      this.activate()
      commandLine.done()
      return 0
    }

    private watchSignal(signal: number): void {
      let sourceId = 0
      sourceId = GLibUnix.signal_add(GLib.PRIORITY_DEFAULT, signal, () => {
        this.signalSources.delete(sourceId)
        this.quit()
        return GLib.SOURCE_REMOVE
      })
      this.signalSources.add(sourceId)
    }

    private teardown(): void {
      for (const source of this.signalSources) GLib.source_remove(source)
      this.signalSources.clear()
      this.window = null
    }
  },
)
