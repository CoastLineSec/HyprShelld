import Adw from "gi://Adw?version=1"
import GLib from "gi://GLib?version=2.0"
import Gtk from "gi://Gtk?version=4.0"

import {
  SETTINGS_GROUPS,
  SETTINGS_PAGES,
  buildPage,
  hasPage,
} from "./pages/index.ts"
import {
  childrenOf,
  pageById,
  sidebarRows,
  validateSettingsRegistry,
  type RegistryView,
  type SettingsPageDescriptor,
} from "./registry.ts"
import { searchSettings } from "./search.ts"

const DEFAULT_WIDTH = 1000
const DEFAULT_HEIGHT = 680
const MINIMUM_WIDTH = 600
const MINIMUM_HEIGHT = 400
const SIDEBAR_WIDTH = 260
const MOUSE_BACK_BUTTON = 8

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
  if (page.status === "planned") row.set_sensitive(false)
  return row as unknown as Gtk.ListBoxRow
}

// A registry that does not resolve is reported, not rendered blank. A broken
// declaration producing an empty pane leaves a reader with nothing to act on.
function registryFailurePage(
  problems: readonly { message: string }[],
): Gtk.Widget {
  return new Adw.StatusPage({
    title: "Settings could not be shown",
    description: problems.map(({ message }) => message).join("\n"),
    iconName: "dialog-error-symbolic",
  })
}

/**
 * A category that has drill-ins but no settings of its own.
 *
 * Showing what is inside before a reader commits to opening it is the one thing
 * a deep settings application cannot do without: the sidebar says a category
 * exists, and this says what it contains.
 */
function landingPage(
  page: SettingsPageDescriptor,
  children: readonly SettingsPageDescriptor[],
  navigate: (id: string) => void,
): Gtk.Widget {
  const preferences = new Adw.PreferencesPage()
  const group = new Adw.PreferencesGroup()
  if (page.description) group.set_description(page.description)

  for (const child of children) {
    const row = new Adw.ActionRow({ title: child.title, activatable: true })
    if (child.description) row.set_subtitle(child.description)
    row.add_prefix(new Gtk.Image({ iconName: child.iconName }))
    row.add_suffix(new Gtk.Image({ iconName: "go-next-symbolic" }))
    if (child.status === "planned") row.set_sensitive(false)
    row.connect("activated", () => navigate(child.id))
    group.add(row)
  }

  preferences.add(group)
  return preferences
}

function placeholderPage(page: SettingsPageDescriptor): Gtk.Widget {
  return new Adw.StatusPage({
    title: page.title,
    description: "This page has no settings yet.",
    iconName: page.iconName,
  })
}

export interface SettingsWindowOptions {
  readonly application: Adw.Application
}

// The Settings window.
//
// Flat sidebar: groups are headings, never collapsible sections. Depth belongs
// in drill-in pages, which the navigation view pushes so a reader always has a
// back button and can see where they are.
//
// Stock libadwaita appearance — the window follows the user's GTK theme, colour
// scheme, icon theme, font and scaling with no HGS overrides. The HGS theme
// layer its other presentation modes need does not exist yet.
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

  const validation = validateSettingsRegistry(SETTINGS_GROUPS, SETTINGS_PAGES, hasPage)
  if (!validation.ok) {
    const failure = new Gtk.Box({ orientation: Gtk.Orientation.VERTICAL })
    failure.append(new Adw.HeaderBar())
    failure.append(registryFailurePage(validation.problems))
    window.set_content(failure)
    return window
  }

  // Planned pages reserve their place in the taxonomy without being shown. The
  // variable reveals them greyed so the skeleton can be navigated while it is
  // being filled in.
  const view: RegistryView = {
    includePlanned: GLib.getenv("HGS_SETTINGS_SHOW_PLANNED") === "1",
  }

  const navigationView = new Adw.NavigationView()

  const contentFor = (page: SettingsPageDescriptor): Gtk.Widget => {
    const built = buildPage(page.id, { navigate: (id) => navigate(id) })
    if (built) return built
    const children = childrenOf(SETTINGS_PAGES, page.id, view)
    if (children.length > 0) return landingPage(page, children, navigate)
    return placeholderPage(page)
  }

  // Pages are built once and kept. Rebuilding per navigation threw away
  // control state, re-ran every page's shell probe, and made async work
  // resolve against widgets that no longer existed.
  const pageCache = new Map<string, Adw.NavigationPage>()

  const navigationPageFor = (
    page: SettingsPageDescriptor,
  ): Adw.NavigationPage => {
    const cached = pageCache.get(page.id)
    if (cached) return cached
    const box = new Gtk.Box({ orientation: Gtk.Orientation.VERTICAL })
    box.append(new Adw.HeaderBar())
    const content = contentFor(page)
    content.set_vexpand(true)
    box.append(content)
    const built = new Adw.NavigationPage({ title: page.title, child: box })
    pageCache.set(page.id, built)
    return built
  }

  // A drill-in pushes onto the stack; a top-level page replaces it, so
  // selecting a category in the sidebar always starts from the top.
  function navigate(id: string): void {
    const page = pageById(SETTINGS_PAGES, id)
    if (!page) return
    const target = navigationPageFor(page)
    if (page.parent === undefined) {
      navigationView.replace([target])
      return
    }
    // A cached page that is already in the stack must be returned to, not
    // pushed a second time.
    if (target.get_parent() !== null) {
      navigationView.pop_to_page(target)
      return
    }
    navigationView.push(target)
  }

  const list = new Gtk.ListBox({ selectionMode: Gtk.SelectionMode.SINGLE })
  list.add_css_class("navigation-sidebar")

  const rowPages = new Map<Gtk.ListBoxRow, SettingsPageDescriptor>()
  const rowById = new Map<string, Gtk.ListBoxRow>()
  const rows = sidebarRows(SETTINGS_GROUPS, SETTINGS_PAGES, view)
  for (const row of rows) {
    if (row.kind === "heading") {
      list.append(headingRow(row.title))
      continue
    }
    const widget = pageRow(row.page)
    list.append(widget)
    rowPages.set(widget, row.page)
    rowById.set(row.page.id, widget)
  }

  list.connect("row-selected", (_source, row) => {
    if (!row) return
    const page = rowPages.get(row)
    if (page) navigate(page.id)
  })

  // Search results replace the list while a query is typed, and the list comes
  // back on Escape. Results carry their full path, because a hit is only useful
  // if a reader can see where it lives.
  const results = new Gtk.ListBox({ selectionMode: Gtk.SelectionMode.NONE })
  results.add_css_class("navigation-sidebar")

  const search = new Gtk.SearchEntry({
    placeholderText: "Search settings",
    marginTop: 6,
    marginBottom: 6,
    marginStart: 6,
    marginEnd: 6,
  })

  const stack = new Gtk.Stack()
  const listScroller = new Gtk.ScrolledWindow({
    child: list,
    hscrollbarPolicy: Gtk.PolicyType.NEVER,
    vexpand: true,
  })
  const resultScroller = new Gtk.ScrolledWindow({
    child: results,
    hscrollbarPolicy: Gtk.PolicyType.NEVER,
    vexpand: true,
  })
  stack.add_named(listScroller, "list")
  stack.add_named(resultScroller, "results")

  search.connect("search-changed", () => {
    const query = search.get_text()
    if (query.trim().length === 0) {
      stack.set_visible_child_name("list")
      return
    }
    let child = results.get_first_child()
    while (child) {
      const next = child.get_next_sibling()
      results.remove(child)
      child = next
    }
    const hits = searchSettings(SETTINGS_PAGES, query, view)
    if (hits.length === 0) {
      const empty = new Adw.ActionRow({ title: "No results", selectable: false })
      results.append(empty)
    }
    for (const hit of hits) {
      const row = new Adw.ActionRow({
        title: hit.page.title,
        subtitle: hit.path,
        activatable: true,
      })
      row.add_prefix(new Gtk.Image({ iconName: hit.page.iconName }))
      row.connect("activated", () => {
        // A drill-in hit opens its parent first, so back leads somewhere sane.
        if (hit.page.parent !== undefined) navigate(hit.page.parent)
        navigate(hit.page.id)
        search.set_text("")
      })
      results.append(row)
    }
    stack.set_visible_child_name("results")
  })
  search.connect("stop-search", () => {
    search.set_text("")
    stack.set_visible_child_name("list")
  })

  const sidebarBox = new Gtk.Box({ orientation: Gtk.Orientation.VERTICAL })
  sidebarBox.append(new Adw.HeaderBar())
  sidebarBox.append(search)
  sidebarBox.append(stack)

  const split = new Adw.NavigationSplitView({
    sidebar: new Adw.NavigationPage({
      title: "HyprGlassShell",
      child: sidebarBox,
    }),
    content: new Adw.NavigationPage({
      title: "Settings",
      child: navigationView,
    }),
    minSidebarWidth: SIDEBAR_WIDTH,
    maxSidebarWidth: SIDEBAR_WIDTH,
  })

  window.set_content(split)

  // The mouse back button navigates back, as it does everywhere else — but
  // only over the content pane; a click in the sidebar is not a navigation.
  const backGesture = new Gtk.GestureClick({ button: MOUSE_BACK_BUTTON })
  backGesture.connect("pressed", () => {
    navigationView.pop()
  })
  navigationView.add_controller(backGesture)

  const first = rows.find((row) => row.kind === "page")
  if (first && first.kind === "page") {
    const widget = rowById.get(first.page.id)
    if (widget) list.select_row(widget)
  }

  return window
}
