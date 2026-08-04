import Adw from "gi://Adw?version=1"
import Gdk from "gi://Gdk?version=4.0"
import GLib from "gi://GLib?version=2.0"
import Gtk from "gi://Gtk?version=4.0"

import stylesheet from "../styles/settings.css"
import {
  SETTINGS_GROUPS,
  SETTINGS_PAGES,
  buildPage,
  hasPage,
} from "./pages/index.ts"
import {
  childrenOf,
  pageById,
  trailOf,
  validateSettingsRegistry,
  type RegistryView,
  type SettingsGroupDescriptor,
  type SettingsPageDescriptor,
} from "./registry.ts"
import { searchSettings } from "./search.ts"
import { readShellStatus } from "./shellStatus.ts"

const DEFAULT_WIDTH = 1120
const DEFAULT_HEIGHT = 760
const MINIMUM_WIDTH = 680
const MINIMUM_HEIGHT = 480
const SIDEBAR_WIDTH = 286
const MOUSE_BACK_BUTTON = 8

const GROUP_ICONS: Readonly<Record<string, string>> = Object.freeze({
  shell: "focus-top-bar-symbolic",
  appearance: "preferences-desktop-appearance-symbolic",
  hyprland: "focus-windows-symbolic",
  devices: "preferences-desktop-display-symbolic",
  network: "network-wireless-symbolic",
  applications: "view-app-grid-symbolic",
  accounts: "system-users-symbolic",
  accessibility: "preferences-desktop-accessibility-symbolic",
  system: "preferences-system-symbolic",
})

function installStyles(window: Adw.ApplicationWindow): void {
  const display = Gdk.Display.get_default()
  if (!display) return
  const provider = new Gtk.CssProvider()
  provider.load_from_string(stylesheet)
  Gtk.StyleContext.add_provider_for_display(
    display,
    provider,
    Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION,
  )
  window.connect("destroy", () => {
    Gtk.StyleContext.remove_provider_for_display(display, provider)
  })
}

function registryFailurePage(
  problems: readonly { message: string }[],
): Gtk.Widget {
  return new Adw.StatusPage({
    title: "Settings could not be shown",
    description: problems.map(({ message }) => message).join("\n"),
    iconName: "dialog-error-symbolic",
  })
}

function navRow(
  title: string,
  iconName: string,
  subtitle?: string,
): Gtk.ListBoxRow {
  const content = new Gtk.Box({
    orientation: Gtk.Orientation.HORIZONTAL,
    spacing: 12,
  })
  content.add_css_class("hyprshelld-settings-nav-item")

  const icon = new Gtk.Image({ iconName })
  icon.add_css_class("hyprshelld-settings-nav-icon")
  content.append(icon)

  const labels = new Gtk.Box({
    orientation: Gtk.Orientation.VERTICAL,
    valign: Gtk.Align.CENTER,
  })
  const titleLabel = new Gtk.Label({ label: title, xalign: 0 })
  labels.append(titleLabel)
  if (subtitle) {
    const detail = new Gtk.Label({ label: subtitle, xalign: 0, ellipsize: 3 })
    detail.add_css_class("dim-label")
    detail.add_css_class("caption")
    labels.append(detail)
  }
  content.append(labels)

  return new Gtk.ListBoxRow({ child: content })
}

function groupPages(
  group: SettingsGroupDescriptor,
  view: RegistryView,
): readonly SettingsPageDescriptor[] {
  return SETTINGS_PAGES.filter(
    (page) =>
      page.parent === undefined &&
      page.group === group.id &&
      (page.status === "ready" || view.includePlanned === true),
  )
}

function pageGroup(page: SettingsPageDescriptor): SettingsGroupDescriptor | null {
  const top = page.parent ? pageById(SETTINGS_PAGES, page.parent) : page
  if (!top?.group) return null
  return SETTINGS_GROUPS.find(({ id }) => id === top.group) ?? null
}

function titleBlock(page: SettingsPageDescriptor): Gtk.Widget {
  const block = new Gtk.Box({
    orientation: Gtk.Orientation.VERTICAL,
    spacing: 5,
  })
  block.add_css_class("hyprshelld-settings-title-block")

  const group = pageGroup(page)
  const trail = trailOf(SETTINGS_PAGES, page.id)
  const breadcrumbParts = [
    group?.title,
    ...trail.slice(0, -1).map(({ title }) => title),
  ].filter((part): part is string => Boolean(part))
  if (breadcrumbParts.length > 0) {
    const breadcrumb = new Gtk.Label({
      label: breadcrumbParts.join("  /  "),
      xalign: 0,
    })
    breadcrumb.add_css_class("hyprshelld-settings-breadcrumb")
    block.append(breadcrumb)
  }

  const title = new Gtk.Label({ label: page.title, xalign: 0 })
  title.add_css_class("hyprshelld-settings-page-title")
  block.append(title)

  if (page.description) {
    const description = new Gtk.Label({ label: page.description, xalign: 0 })
    description.set_wrap(true)
    description.add_css_class("hyprshelld-settings-page-description")
    block.append(description)
  }
  return block
}

function domainTitleBlock(group: SettingsGroupDescriptor): Gtk.Widget {
  const block = new Gtk.Box({
    orientation: Gtk.Orientation.VERTICAL,
    spacing: 5,
  })
  block.add_css_class("hyprshelld-settings-title-block")
  const breadcrumb = new Gtk.Label({ label: "Settings", xalign: 0 })
  breadcrumb.add_css_class("hyprshelld-settings-breadcrumb")
  block.append(breadcrumb)
  const title = new Gtk.Label({ label: group.title, xalign: 0 })
  title.add_css_class("hyprshelld-settings-page-title")
  block.append(title)
  return block
}

function pageFrame(
  title: string,
  heading: Gtk.Widget,
  content: Gtk.Widget,
): Adw.NavigationPage {
  const box = new Gtk.Box({ orientation: Gtk.Orientation.VERTICAL })
  box.add_css_class("hyprshelld-settings-content")
  box.append(new Adw.HeaderBar())
  box.append(heading)
  content.set_vexpand(true)
  box.append(content)
  return new Adw.NavigationPage({ title, child: box })
}

function serviceFooter(): Gtk.Widget {
  const dot = new Gtk.Box({ valign: Gtk.Align.CENTER })
  dot.add_css_class("hyprshelld-settings-service-dot")

  const title = new Gtk.Label({ label: "Checking HyprShelld service…", xalign: 0 })
  title.add_css_class("hyprshelld-settings-service-title")
  const detail = new Gtk.Label({ label: "Settings remains independent", xalign: 0 })
  detail.add_css_class("hyprshelld-settings-service-detail")
  detail.set_ellipsize(3)

  const labels = new Gtk.Box({ orientation: Gtk.Orientation.VERTICAL })
  labels.append(title)
  labels.append(detail)

  const footer = new Gtk.Box({
    orientation: Gtk.Orientation.HORIZONTAL,
    spacing: 10,
  })
  footer.add_css_class("hyprshelld-settings-service")
  footer.append(dot)
  footer.append(labels)

  GLib.idle_add(GLib.PRIORITY_DEFAULT_IDLE, () => {
    void readShellStatus().then((status) => {
      if (footer.get_root() === null) return
      dot.remove_css_class("running")
      dot.remove_css_class("warning")
      if (status.kind === "running") {
        dot.add_css_class("running")
        title.set_label("HyprShelld service is running")
        detail.set_label(`${status.status.bars.count} panel${status.status.bars.count === 1 ? "" : "s"} active`)
      } else if (status.kind === "not-running") {
        title.set_label("HyprShelld service is not running")
        detail.set_label("Settings remains available")
      } else {
        dot.add_css_class("warning")
        title.set_label("HyprShelld service needs attention")
        detail.set_label(status.reason)
      }
    }).catch(() => {
      if (footer.get_root() === null) return
      dot.add_css_class("warning")
      title.set_label("Service status unavailable")
      detail.set_label("Settings remains available")
    })
    return GLib.SOURCE_REMOVE
  })

  return footer
}

export interface SettingsWindowOptions {
  readonly application: Adw.Application
}

/** The HyprShelld visual shell around the existing validated Settings pages. */
export function createSettingsWindow(
  options: SettingsWindowOptions,
): Adw.ApplicationWindow {
  const window = new Adw.ApplicationWindow({
    application: options.application,
    title: "HyprShelld Settings",
    defaultWidth: DEFAULT_WIDTH,
    defaultHeight: DEFAULT_HEIGHT,
  })
  window.set_size_request(MINIMUM_WIDTH, MINIMUM_HEIGHT)
  window.add_css_class("hyprshelld-settings-experience")
  installStyles(window)

  const validation = validateSettingsRegistry(SETTINGS_GROUPS, SETTINGS_PAGES, hasPage)
  if (!validation.ok) {
    const failure = new Gtk.Box({ orientation: Gtk.Orientation.VERTICAL })
    failure.append(new Adw.HeaderBar())
    failure.append(registryFailurePage(validation.problems))
    window.set_content(failure)
    return window
  }

  const view: RegistryView = {
    includePlanned: GLib.getenv("HYPRSHELLD_SETTINGS_SHOW_PLANNED") === "1",
  }
  const navigationView = new Adw.NavigationView()
  const pageCache = new Map<string, Adw.NavigationPage>()
  const domainCache = new Map<string, Adw.NavigationPage>()

  const navigationPageFor = (page: SettingsPageDescriptor): Adw.NavigationPage => {
    const cached = pageCache.get(page.id)
    if (cached) return cached
    const built = buildPage(page.id, {
      navigate: (id) => navigate(id),
    })
    let content: Gtk.Widget
    if (built) {
      content = built
    } else {
      const children = childrenOf(SETTINGS_PAGES, page.id, view)
      const preferences = new Adw.PreferencesPage()
      const group = new Adw.PreferencesGroup()
      for (const child of children) {
        const row = new Adw.ActionRow({
          title: child.title,
          subtitle: child.description ?? "",
          activatable: child.status === "ready",
        })
        row.add_prefix(new Gtk.Image({ iconName: child.iconName }))
        row.add_suffix(new Gtk.Image({ iconName: "go-next-symbolic" }))
        row.set_sensitive(child.status === "ready")
        row.connect("activated", () => navigate(child.id))
        group.add(row)
      }
      preferences.add(group)
      content = preferences
    }
    const framed = pageFrame(page.title, titleBlock(page), content)
    pageCache.set(page.id, framed)
    return framed
  }

  const domainPageFor = (group: SettingsGroupDescriptor): Adw.NavigationPage => {
    const cached = domainCache.get(group.id)
    if (cached) return cached
    const preferences = new Adw.PreferencesPage()
    const rows = new Adw.PreferencesGroup()
    for (const page of groupPages(group, view)) {
      const row = new Adw.ActionRow({
        title: page.title,
        subtitle: page.description ?? "",
        activatable: page.status === "ready",
      })
      row.add_css_class("hyprshelld-settings-domain-row")
      row.add_prefix(new Gtk.Image({ iconName: page.iconName }))
      row.add_suffix(new Gtk.Image({ iconName: "go-next-symbolic" }))
      row.set_sensitive(page.status === "ready")
      row.connect("activated", () => navigate(page.id))
      rows.add(row)
    }
    preferences.add(rows)
    const framed = pageFrame(group.title, domainTitleBlock(group), preferences)
    domainCache.set(group.id, framed)
    return framed
  }

  function showPage(target: Adw.NavigationPage, replace: boolean): void {
    if (replace) {
      navigationView.replace([target])
      return
    }
    if (target.get_parent() !== null) {
      navigationView.pop_to_page(target)
      return
    }
    navigationView.push(target)
  }

  function navigate(id: string): void {
    const page = pageById(SETTINGS_PAGES, id)
    if (!page) return
    showPage(navigationPageFor(page), page.parent === undefined)
  }

  function navigateGroup(group: SettingsGroupDescriptor): void {
    const pages = groupPages(group, view)
    if (pages.length === 1 && pages[0].status === "ready") {
      showPage(navigationPageFor(pages[0]), true)
      return
    }
    showPage(domainPageFor(group), true)
  }

  const sidebarList = new Gtk.ListBox({ selectionMode: Gtk.SelectionMode.SINGLE })
  sidebarList.add_css_class("hyprshelld-settings-nav")

  type Destination =
    | Readonly<{ kind: "page"; page: SettingsPageDescriptor }>
    | Readonly<{ kind: "group"; group: SettingsGroupDescriptor }>
  const destinations = new Map<Gtk.ListBoxRow, Destination>()

  for (const group of SETTINGS_GROUPS) {
    const pages = groupPages(group, view)
    if (pages.length === 0) continue
    if (group.title.length === 0) {
      for (const page of pages) {
        const row = navRow(page.title, page.iconName)
        sidebarList.append(row)
        destinations.set(row, { kind: "page", page })
      }
      continue
    }
    const row = navRow(
      group.title,
      GROUP_ICONS[group.id] ?? pages[0].iconName,
    )
    sidebarList.append(row)
    destinations.set(row, { kind: "group", group })
  }

  sidebarList.connect("row-selected", (_source, row) => {
    if (!row) return
    const destination = destinations.get(row)
    if (!destination) return
    if (destination.kind === "page") navigate(destination.page.id)
    else navigateGroup(destination.group)
  })

  const results = new Gtk.ListBox({ selectionMode: Gtk.SelectionMode.NONE })
  results.add_css_class("hyprshelld-settings-nav")
  const search = new Gtk.SearchEntry({ placeholderText: "Search settings" })
  search.add_css_class("hyprshelld-settings-search")

  const stack = new Gtk.Stack()
  stack.add_named(
    new Gtk.ScrolledWindow({
      child: sidebarList,
      hscrollbarPolicy: Gtk.PolicyType.NEVER,
      vexpand: true,
    }),
    "navigation",
  )
  stack.add_named(
    new Gtk.ScrolledWindow({
      child: results,
      hscrollbarPolicy: Gtk.PolicyType.NEVER,
      vexpand: true,
    }),
    "results",
  )

  search.connect("search-changed", () => {
    const query = search.get_text().trim()
    if (query.length === 0) {
      stack.set_visible_child_name("navigation")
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
      const empty = navRow("No settings found", "edit-find-symbolic")
      empty.set_selectable(false)
      empty.set_activatable(false)
      results.append(empty)
    }
    for (const hit of hits) {
      const group = pageGroup(hit.page)
      const path = [group?.title, hit.path].filter(Boolean).join("  /  ")
      const row = navRow(hit.page.title, hit.page.iconName, path)
      row.connect("activate", () => {
        if (hit.page.parent) navigate(hit.page.parent)
        navigate(hit.page.id)
        search.set_text("")
      })
      results.append(row)
    }
    stack.set_visible_child_name("results")
  })
  search.connect("stop-search", () => {
    search.set_text("")
    stack.set_visible_child_name("navigation")
  })

  const brandIcon = new Gtk.Box({
    halign: Gtk.Align.CENTER,
    valign: Gtk.Align.CENTER,
  })
  brandIcon.add_css_class("hyprshelld-settings-brand-icon")
  brandIcon.append(new Gtk.Image({ iconName: "preferences-system-symbolic" }))
  const brandTitle = new Gtk.Label({ label: "Settings", xalign: 0 })
  brandTitle.add_css_class("hyprshelld-settings-brand-title")
  const brand = new Gtk.Box({
    orientation: Gtk.Orientation.HORIZONTAL,
    spacing: 10,
  })
  brand.add_css_class("hyprshelld-settings-brand")
  brand.append(brandIcon)
  brand.append(brandTitle)

  const sidebar = new Gtk.Box({ orientation: Gtk.Orientation.VERTICAL })
  sidebar.add_css_class("hyprshelld-settings-sidebar")
  sidebar.append(new Adw.HeaderBar())
  sidebar.append(brand)
  sidebar.append(search)
  sidebar.append(stack)
  sidebar.append(serviceFooter())

  const split = new Adw.NavigationSplitView({
    sidebar: new Adw.NavigationPage({ title: "Settings", child: sidebar }),
    content: new Adw.NavigationPage({
      title: "HyprShelld Settings",
      child: navigationView,
    }),
    minSidebarWidth: SIDEBAR_WIDTH,
    maxSidebarWidth: SIDEBAR_WIDTH,
  })
  window.set_content(split)

  const backGesture = new Gtk.GestureClick({ button: MOUSE_BACK_BUTTON })
  backGesture.connect("pressed", () => navigationView.pop())
  navigationView.add_controller(backGesture)

  const first = sidebarList.get_row_at_index(0)
  if (first) sidebarList.select_row(first)
  return window
}
