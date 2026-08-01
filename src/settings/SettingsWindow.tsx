import Adw from "gi://Adw?version=1"
import Gtk from "gi://Gtk?version=4.0"

import {
  SETTINGS_GROUPS,
  SETTINGS_PAGES,
  buildPage,
} from "./pages/index.ts"
import {
  sidebarRows,
  validateSettingsRegistry,
  type SettingsPageDescriptor,
} from "./registry.ts"

const DEFAULT_WIDTH = 960
const DEFAULT_HEIGHT = 640
const MINIMUM_WIDTH = 600
const MINIMUM_HEIGHT = 400
const SIDEBAR_WIDTH = 240

function headingRow(title: string): Gtk.ListBoxRow {
  const label = new Gtk.Label({
    label: title,
    xalign: 0,
    marginTop: 12,
    marginBottom: 4,
    marginStart: 12,
    marginEnd: 12,
  })
  label.add_css_class("heading")
  label.add_css_class("dim-label")
  const row = new Gtk.ListBoxRow({ child: label, selectable: false })
  row.set_activatable(false)
  return row
}

function pageRow(page: SettingsPageDescriptor): Gtk.ListBoxRow {
  const row = new Adw.ActionRow({ title: page.title })
  if (page.description) row.set_subtitle(page.description)
  row.add_prefix(new Gtk.Image({ iconName: page.iconName }))
  return row as unknown as Gtk.ListBoxRow
}

// A registry that does not resolve is reported, not rendered blank. The
// abandoned implementation shipped without this check and a broken page
// produced an empty content area with nothing to act on.
function registryFailurePage(problems: readonly { message: string }[]): Gtk.Widget {
  return new Adw.StatusPage({
    title: "Settings could not be shown",
    description: problems.map(({ message }) => message).join("\n"),
    iconName: "dialog-error-symbolic",
  })
}

export interface SettingsWindowOptions {
  readonly application: Adw.Application
}

// The Settings window.
//
// Flat sidebar: groups are headings, never collapsible sections. Depth belongs
// in drill-in pages so a reader can always see where they are.
//
// Stock libadwaita appearance — the window follows the user's GTK theme,
// colour scheme, icon theme, font and scaling with no HGS overrides. The HGS
// theme layer its other presentation modes need does not exist yet.
export function createSettingsWindow(
  options: SettingsWindowOptions,
): Adw.ApplicationWindow {
  const window = new Adw.ApplicationWindow({
    application: options.application,
    title: "HyprGlassShell Settings",
    defaultWidth: DEFAULT_WIDTH,
    defaultHeight: DEFAULT_HEIGHT,
  })
  window.set_size_request(MINIMUM_WIDTH, MINIMUM_HEIGHT)

  const validation = validateSettingsRegistry(SETTINGS_GROUPS, SETTINGS_PAGES)
  if (!validation.ok) {
    const failure = new Gtk.Box({ orientation: Gtk.Orientation.VERTICAL })
    failure.append(new Adw.HeaderBar())
    failure.append(registryFailurePage(validation.problems))
    window.set_content(failure)
    return window
  }

  const rows = sidebarRows(SETTINGS_GROUPS, SETTINGS_PAGES)
  const list = new Gtk.ListBox({ selectionMode: Gtk.SelectionMode.SINGLE })
  list.add_css_class("navigation-sidebar")

  const selectable: SettingsPageDescriptor[] = []
  for (const row of rows) {
    if (row.kind === "heading") {
      list.append(headingRow(row.title))
      continue
    }
    list.append(pageRow(row.page))
    selectable.push(row.page)
  }

  const content = new Adw.Bin()
  const contentPage = new Adw.NavigationPage({
    title: "Settings",
    child: (() => {
      const box = new Gtk.Box({ orientation: Gtk.Orientation.VERTICAL })
      box.append(new Adw.HeaderBar())
      box.append(content)
      content.set_vexpand(true)
      return box
    })(),
  })

  const show = (page: SettingsPageDescriptor): void => {
    contentPage.set_title(page.title)
    const built = buildPage(page.id)
    content.set_child(
      built ??
        new Adw.StatusPage({
          title: page.title,
          description: `No view is registered for "${page.id}".`,
          iconName: "dialog-error-symbolic",
        }),
    )
  }

  list.connect("row-selected", (_source, row) => {
    if (!row) return
    const index = [...list].indexOf(row)
    let seen = 0
    for (let at = 0; at <= index; at += 1) {
      if (rows[at]?.kind === "page") seen += 1
    }
    const page = selectable[seen - 1]
    if (page) show(page)
  })

  const scroller = new Gtk.ScrolledWindow({
    child: list,
    hscrollbarPolicy: Gtk.PolicyType.NEVER,
    vexpand: true,
  })
  const sidebarBox = new Gtk.Box({ orientation: Gtk.Orientation.VERTICAL })
  sidebarBox.append(new Adw.HeaderBar())
  sidebarBox.append(scroller)

  const split = new Adw.NavigationSplitView({
    sidebar: new Adw.NavigationPage({
      title: "HyprGlassShell",
      child: sidebarBox,
    }),
    content: contentPage,
    minSidebarWidth: SIDEBAR_WIDTH,
    maxSidebarWidth: SIDEBAR_WIDTH,
  })

  window.set_content(split)

  const first = list.get_row_at_index(rows[0]?.kind === "heading" ? 1 : 0)
  if (first) list.select_row(first)

  return window
}
