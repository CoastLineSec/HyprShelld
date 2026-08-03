import Adw from "gi://Adw?version=1"
import Gtk from "gi://Gtk?version=4.0"

import type { ConfigEdit } from "../../config/ConfigWriter.ts"
import type { ConfigPath } from "../../config/document.ts"
import type { SettingChangeOutcome } from "../ConfigurationStore.ts"
import { configurationStore } from "../store.ts"
import { failureText } from "./feedback.ts"

export interface WritingPage {
  /** The widget to hand back from the page factory. */
  readonly widget: Gtk.Widget
  /** The preferences page to add groups to. */
  readonly page: Adw.PreferencesPage
  /**
   * Writes one value, then reports the outcome.
   *
   * Does nothing while controls are being brought back in line with the file,
   * so a correction is never mistaken for a new edit and written back.
   */
  change(path: ConfigPath, value: unknown): void
  /**
   * Writes several values as one change.
   *
   * Needed where a value is only valid alongside another — selecting specific
   * monitors requires the list of them in the same write, or the document is
   * momentarily invalid and the whole reload is refused.
   */
  changeMany(edits: readonly ConfigEdit[]): void
  /** Runs `apply` with edits suppressed, for setting controls from the file. */
  settle(apply: () => void): void
  /** Loads the configuration, then shows it. Call once, after building rows. */
  start(show: () => void): void
}

/**
 * A page that writes configuration.
 *
 * Every writing page needs the same three things: a banner for outcomes a
 * reader must see, suppression so programmatic updates are not written back,
 * and a revert to the file's value when a write is refused. Sharing them keeps
 * that behaviour identical everywhere rather than re-derived per page.
 */
export function writingPage(): WritingPage {
  const store = configurationStore()
  const banner = new Adw.Banner({ revealed: false })
  const page = new Adw.PreferencesPage()

  const widget = new Gtk.Box({ orientation: Gtk.Orientation.VERTICAL })
  widget.append(banner)
  widget.append(page)
  page.set_vexpand(true)

  const report = (outcome: SettingChangeOutcome): void => {
    const text = failureText(outcome)
    if (text === null) {
      banner.set_revealed(false)
      return
    }
    banner.set_title(text)
    banner.set_revealed(true)
  }

  let settling = false
  const settle = (apply: () => void): void => {
    settling = true
    try {
      apply()
    } finally {
      settling = false
    }
  }

  let showAll: () => void = () => undefined

  // Writes run strictly one after another. A second edit fired before the
  // first finished used to capture the pre-write file text as its base and
  // be refused as stale; queued here, each change reads the store the
  // previous one refreshed.
  let writes: Promise<void> = Promise.resolve()

  const changeMany = (edits: readonly ConfigEdit[]): void => {
    if (settling) return
    writes = writes.then(() =>
      store
        .change(edits)
        .then((outcome) => {
          report(outcome)
          // Reverts a refused change, and picks up a file that moved
          // underneath.
          if (outcome.kind !== "saved") settle(showAll)
        })
        .catch((error: unknown) => {
          report({
            kind: "failed",
            message: error instanceof Error ? error.message : String(error),
          })
          settle(showAll)
        }),
    )
  }

  const change = (path: ConfigPath, value: unknown): void => {
    changeMany([{ path, value }])
  }

  const start = (show: () => void): void => {
    showAll = show
    store.subscribeExternalChanges(() => {
      // The store already reloaded; bring the controls in line unless the
      // page has been torn down with its window.
      if (widget.get_root() !== null) settle(showAll)
    })
    store
      .load()
      .then(() => settle(show))
      .catch((error: unknown) => {
        report({
          kind: "failed",
          message: error instanceof Error ? error.message : String(error),
        })
      })
  }

  return { widget, page, change, changeMany, settle, start }
}
