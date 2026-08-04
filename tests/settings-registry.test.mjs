import assert from "node:assert/strict"
import { readFileSync } from "node:fs"
import { dirname, join } from "node:path"
import test from "node:test"
import { fileURLToPath } from "node:url"

const projectRoot = dirname(dirname(fileURLToPath(import.meta.url)))

import {
  childrenOf,
  pageById,
  sidebarRows,
  trailOf,
  validateSettingsRegistry,
  breadcrumbOf,
} from "../src/settings/registry.ts"
import { searchSettings } from "../src/settings/search.ts"
import {
  SETTINGS_GROUPS,
  SETTINGS_PAGES,
} from "../src/settings/pages/descriptors.ts"

const groups = [
  { id: "shell", title: "Shell" },
  { id: "system", title: "System" },
]
const pages = [
  {
    id: "overview",
    title: "Overview",
    group: "shell",
    iconName: "a",
    status: "ready",
  },
  {
    id: "about",
    title: "About",
    group: "system",
    iconName: "b",
    status: "ready",
  },
]

test("the shipped registry is valid", () => {
  const result = validateSettingsRegistry(SETTINGS_GROUPS, SETTINGS_PAGES)
  assert.deepEqual(result.problems, [])
  assert.equal(result.ok, true)
})

test("every shipped top-level page belongs to a declared group", () => {
  const declared = new Set(SETTINGS_GROUPS.map(({ id }) => id))
  for (const page of SETTINGS_PAGES) {
    if (page.parent !== undefined) continue
    assert.equal(declared.has(page.group), true, `${page.id} has no group`)
  }
})

test("every shipped drill-in resolves to a top-level parent", () => {
  for (const page of SETTINGS_PAGES) {
    if (page.parent === undefined) continue
    const parent = pageById(SETTINGS_PAGES, page.parent)
    assert.ok(parent, `${page.id} has no parent`)
    assert.equal(parent.parent, undefined, `${page.id} is three levels deep`)
  }
})

test("rejects a page whose group was never declared", () => {
  const result = validateSettingsRegistry(groups, [
    ...pages,
    {
      id: "orphan",
      title: "Orphan",
      group: "nowhere",
      iconName: "c",
      status: "ready",
    },
  ])
  assert.equal(result.ok, false)
  assert.equal(result.problems[0].code, "unknown-group")
  assert.match(result.problems[0].message, /nowhere/)
})

test("rejects duplicate page ids", () => {
  const result = validateSettingsRegistry(groups, [
    ...pages,
    {
      id: "overview",
      title: "Repeat",
      group: "shell",
      iconName: "c",
      status: "ready",
    },
  ])
  assert.equal(result.ok, false)
  assert.equal(result.problems[0].code, "duplicate-page-id")
})

test("rejects ids that are not stable identifiers", () => {
  for (const id of ["", "Overview", "over view", "over_view", "-lead"]) {
    const result = validateSettingsRegistry(groups, [
      { id, title: "Any", group: "shell", iconName: "c", status: "ready" },
    ])
    assert.equal(result.ok, false, `${JSON.stringify(id)} was accepted`)
  }
})

test("rejects an empty title or icon", () => {
  assert.equal(
    validateSettingsRegistry(groups, [
      { id: "blank", title: "  ", group: "shell", iconName: "c", status: "ready" },
    ]).ok,
    false,
  )
  assert.equal(
    validateSettingsRegistry(groups, [
      { id: "blank", title: "Blank", group: "shell", iconName: "", status: "ready" },
    ]).ok,
    false,
  )
})

test("rejects a registry with no pages at all", () => {
  const result = validateSettingsRegistry(groups, [])
  assert.equal(result.ok, false)
  assert.equal(result.problems[0].code, "empty-registry")
})

test("rejects a drill-in whose parent was never declared", () => {
  const result = validateSettingsRegistry(groups, [
    ...pages,
    {
      id: "orphan",
      title: "Orphan",
      parent: "nowhere",
      iconName: "c",
      status: "ready",
    },
  ])
  assert.equal(result.ok, false)
  assert.equal(result.problems[0].code, "unknown-parent")
})

test("rejects a third level of navigation", () => {
  const result = validateSettingsRegistry(groups, [
    ...pages,
    {
      id: "child",
      title: "Child",
      parent: "overview",
      iconName: "c",
      status: "ready",
    },
    {
      id: "grandchild",
      title: "Grandchild",
      parent: "child",
      iconName: "d",
      status: "ready",
    },
  ])
  assert.equal(result.ok, false)
  assert.equal(result.problems[0].code, "nested-parent")
})

test("rejects a page that drills in from itself", () => {
  const result = validateSettingsRegistry(groups, [
    ...pages,
    { id: "loop", title: "Loop", parent: "loop", iconName: "c", status: "ready" },
  ])
  assert.equal(result.ok, false)
  assert.equal(
    result.problems.some(({ code }) => code === "self-parent"),
    true,
  )
})

test("rejects a two-page parent cycle", () => {
  const result = validateSettingsRegistry(groups, [
    ...pages,
    { id: "left", title: "Left", parent: "right", iconName: "c", status: "ready" },
    { id: "right", title: "Right", parent: "left", iconName: "d", status: "ready" },
  ])
  assert.equal(result.ok, false)
  assert.equal(
    result.problems.every(({ code }) => code === "nested-parent"),
    true,
  )
})

test("rejects a top-level page with no group and a drill-in with one", () => {
  const missing = validateSettingsRegistry(groups, [
    { id: "loose", title: "Loose", iconName: "c", status: "ready" },
  ])
  assert.equal(missing.problems[0].code, "missing-group")

  const extra = validateSettingsRegistry(groups, [
    ...pages,
    {
      id: "child",
      title: "Child",
      parent: "overview",
      group: "shell",
      iconName: "c",
      status: "ready",
    },
  ])
  assert.equal(extra.problems[0].code, "unexpected-group")
})

test("allows exactly one untitled group, for the pinned entry", () => {
  const pinned = [{ id: "start", title: "" }, ...groups]
  assert.equal(validateSettingsRegistry(pinned, pages).ok, true)

  const two = [{ id: "start", title: "" }, { id: "other", title: "" }, ...groups]
  const result = validateSettingsRegistry(two, pages)
  assert.equal(result.ok, false)
  assert.equal(result.problems[0].code, "duplicate-group-title")
})

test("the sidebar is flat, with a heading per non-empty group", () => {
  assert.deepEqual(
    sidebarRows(groups, pages).map((row) =>
      row.kind === "heading" ? `# ${row.title}` : row.page.id,
    ),
    ["# Shell", "overview", "# System", "about"],
  )
})

test("an untitled group contributes pages but no heading", () => {
  const rows = sidebarRows(
    [{ id: "start", title: "" }, ...groups],
    [
      {
        id: "home",
        title: "Home",
        group: "start",
        iconName: "h",
        status: "ready",
      },
      ...pages,
    ],
  )
  assert.deepEqual(
    rows.map((row) => (row.kind === "heading" ? `# ${row.title}` : row.page.id)),
    ["home", "# Shell", "overview", "# System", "about"],
  )
})

test("a group with no pages contributes no heading", () => {
  const rows = sidebarRows([...groups, { id: "empty", title: "Empty" }], pages)
  assert.equal(
    rows.some((row) => row.kind === "heading" && row.title === "Empty"),
    false,
  )
})

test("drill-in pages never appear in the sidebar", () => {
  const rows = sidebarRows(groups, [
    ...pages,
    {
      id: "child",
      title: "Child",
      parent: "overview",
      iconName: "c",
      status: "ready",
    },
  ])
  assert.equal(
    rows.some((row) => row.kind === "page" && row.page.id === "child"),
    false,
  )
})

test("a planned page is hidden unless planned pages are requested", () => {
  const declared = [
    ...pages,
    {
      id: "later",
      title: "Later",
      group: "shell",
      iconName: "c",
      status: "planned",
    },
  ]
  const shown = sidebarRows(groups, declared)
  assert.equal(
    shown.some((row) => row.kind === "page" && row.page.id === "later"),
    false,
  )

  const all = sidebarRows(groups, declared, { includePlanned: true })
  assert.equal(
    all.some((row) => row.kind === "page" && row.page.id === "later"),
    true,
  )
})

test("children are listed in declaration order, planned ones hidden", () => {
  const declared = [
    ...pages,
    {
      id: "one",
      title: "One",
      parent: "overview",
      iconName: "c",
      status: "ready",
    },
    {
      id: "two",
      title: "Two",
      parent: "overview",
      iconName: "d",
      status: "planned",
    },
  ]
  assert.deepEqual(
    childrenOf(declared, "overview").map(({ id }) => id),
    ["one"],
  )
  assert.deepEqual(
    childrenOf(declared, "overview", { includePlanned: true }).map(({ id }) => id),
    ["one", "two"],
  )
})

test("the trail is the page for a category and both for a drill-in", () => {
  const declared = [
    ...pages,
    {
      id: "child",
      title: "Child",
      parent: "overview",
      iconName: "c",
      status: "ready",
    },
  ]
  assert.deepEqual(
    trailOf(declared, "overview").map(({ title }) => title),
    ["Overview"],
  )
  assert.deepEqual(
    trailOf(declared, "child").map(({ title }) => title),
    ["Overview", "Child"],
  )
})

test("every ready page has a view registered for it", () => {
  // A descriptor without a factory renders a placeholder rather than a blank
  // pane, but a ready page reaching that state should never happen. The factory
  // table imports GTK, so match on source rather than importing it.
  const source = readFileSync(
    join(projectRoot, "src", "settings", "pages", "index.ts"),
    "utf8",
  )
  const factories = source.slice(
    source.indexOf("FACTORIES"),
    source.indexOf("/** Whether a page has a view"),
  )
  for (const page of SETTINGS_PAGES) {
    if (page.status !== "ready") continue
    // A ready parent with a ready child renders as a landing page; only a
    // ready leaf needs a factory of its own.
    const hasReadyChild = SETTINGS_PAGES.some(
      (child) => child.parent === page.id && child.status === "ready",
    )
    if (hasReadyChild) continue
    assert.match(
      factories,
      new RegExp(`["\\s]${page.id}["]?:`),
      `no view is registered for the ready "${page.id}" page`,
    )
  }
})

test("a ready page cannot hide behind a planned parent", () => {
  // This is how the Diagnostics page silently vanished: ready itself, but
  // its parent was planned, so no sidebar row and no landing page led to it.
  const result = validateSettingsRegistry(
    [{ id: "system", title: "System" }],
    [
      {
        id: "advanced",
        title: "Advanced",
        group: "system",
        iconName: "icon",
        status: "planned",
        keywords: [],
      },
      {
        id: "advanced/diagnostics",
        title: "Diagnostics",
        parent: "advanced",
        iconName: "icon",
        status: "ready",
        keywords: [],
      },
    ],
    () => true,
  )
  assert.equal(result.ok, false)
  assert.ok(
    result.problems.some(({ code }) => code === "ready-under-planned"),
    JSON.stringify(result.problems),
  )
})

test("a ready page needs a factory or a ready child", () => {
  const pages = [
    {
      id: "hollow",
      title: "Hollow",
      group: "system",
      iconName: "icon",
      status: "ready",
      keywords: [],
    },
  ]
  const withoutFactory = validateSettingsRegistry(
    [{ id: "system", title: "System" }],
    pages,
    () => false,
  )
  assert.equal(withoutFactory.ok, false)
  assert.ok(
    withoutFactory.problems.some(
      ({ code }) => code === "ready-without-content",
    ),
    JSON.stringify(withoutFactory.problems),
  )
  const withFactory = validateSettingsRegistry(
    [{ id: "system", title: "System" }],
    pages,
    () => true,
  )
  assert.equal(withFactory.ok, true)
})

test("a planned page needs no view, so the taxonomy can be declared early", () => {
  const planned = SETTINGS_PAGES.filter(({ status }) => status === "planned")
  assert.ok(
    planned.length > 0,
    "the taxonomy should declare the categories still to be filled",
  )
})

// ── Search ────────────────────────────────────────────────────────────────

test("search finds a page by a mechanism name it never displays", () => {
  // The organising law hides "dwindle" from every title and subtitle. Search is
  // what keeps it reachable for a reader who arrives knowing the config key.
  const shown = SETTINGS_PAGES.map(
    ({ title, description }) => `${title} ${description ?? ""}`,
  ).join(" ")
  assert.equal(
    shown.toLowerCase().includes("dwindle"),
    false,
    "no page should display the mechanism name",
  )

  const hits = searchSettings(SETTINGS_PAGES, "dwindle", {
    includePlanned: true,
  })
  assert.equal(hits.length > 0, true)
  assert.equal(hits[0].page.id, "windows/layout")
  assert.equal(hits[0].path, "Windows › Layout")
})

test("search ranks a title match above a keyword match", () => {
  const hits = searchSettings(SETTINGS_PAGES, "displays", {
    includePlanned: true,
  })
  assert.equal(hits[0].page.id, "displays")
})

test("search excludes planned pages by default", () => {
  assert.deepEqual(searchSettings(SETTINGS_PAGES, "dwindle"), [])
  assert.equal(searchSettings(SETTINGS_PAGES, "diagnostics").length > 0, true)
})

test("an empty query returns nothing rather than everything", () => {
  assert.deepEqual(searchSettings(SETTINGS_PAGES, "   "), [])
})

// ── The organising law ────────────────────────────────────────────────────

test("leaf pages are named for their effect rather than their backend", () => {
  // A setting lives where its effect lives. A page named for a program is the
  // failure this taxonomy exists to avoid, and it is the shape every other
  // Hyprland configuration GUI takes.
  const forbidden = [
    "hyprland",
    "hyprlock",
    "hypridle",
    "hyprpaper",
    "hyprpm",
    "hyprctl",
    "wayland",
    "systemd",
  ]
  for (const page of SETTINGS_PAGES) {
    for (const word of forbidden) {
      assert.equal(
        page.title.toLowerCase().includes(word),
        false,
        `page "${page.id}" is titled after ${word}`,
      )
    }
  }
})

test("the navigation domains match the HyprShelld Settings information architecture", () => {
  assert.deepEqual(
    SETTINGS_GROUPS.map(({ id, title }) => [id, title]),
    [
      ["start", ""],
      ["shell", "Shell"],
      ["appearance", "Appearance"],
      ["hyprland", "Hyprland"],
      ["devices", "Devices"],
      ["network", "Network"],
      ["applications", "Applications"],
      ["accounts", "Accounts"],
      ["accessibility", "Accessibility"],
      ["system", "System"],
    ],
  )
})

test("the Quiet Depth window is the sole Settings presentation", () => {
  const application = readFileSync(
    join(projectRoot, "src", "settings", "SettingsApplication.ts"),
    "utf8",
  )
  const window = readFileSync(
    join(projectRoot, "src", "settings", "SettingsWindow.tsx"),
    "utf8",
  )
  assert.match(application, /createSettingsWindow\(\{ application: this \}\)/)
  assert.doesNotMatch(application, /HYPRSHELLD_SETTINGS_CLASSIC/)
  assert.match(window, /hyprshelld-settings-sidebar/)
  assert.match(window, /serviceFooter\(\)/)
})

test("Settings preserves drill-in history for header and mouse navigation", () => {
  const window = readFileSync(
    join(projectRoot, "src", "settings", "SettingsWindow.tsx"),
    "utf8",
  )
  assert.match(window, /MOUSE_BACK_BUTTON = 8/)
  assert.match(window, /MOUSE_FORWARD_BUTTON = 9/)
  assert.match(window, /navigationView\.connect\("popped"/)
  assert.match(window, /navigationView\.connect\("get-next-page"/)
  assert.match(window, /showPage\(navigationPageFor\(page\), false\)/)
  assert.match(window, /window\.add_controller\(gesture\)/)
  assert.match(window, /Gtk\.PropagationPhase\.CAPTURE/)
})

test("Settings breadcrumbs identify the location and exclude the current page", () => {
  assert.equal(breadcrumbOf(SETTINGS_GROUPS, SETTINGS_PAGES, "home"), null)
  assert.equal(
    breadcrumbOf(SETTINGS_GROUPS, SETTINGS_PAGES, "dash-panel"),
    "Shell /",
  )
  assert.equal(
    breadcrumbOf(SETTINGS_GROUPS, SETTINGS_PAGES, "colors"),
    "Appearance /",
  )
  assert.equal(
    breadcrumbOf(SETTINGS_GROUPS, SETTINGS_PAGES, "fluid-glass"),
    "Appearance /",
  )
  assert.equal(
    breadcrumbOf(SETTINGS_GROUPS, SETTINGS_PAGES, "advanced/diagnostics"),
    "System / Advanced /",
  )
})

test("Settings keeps breadcrumb navigation in the context and a collapsible ribbon", () => {
  const window = readFileSync(
    join(projectRoot, "src", "settings", "SettingsWindow.tsx"),
    "utf8",
  )
  assert.match(window, /new Adw\.HeaderBar\(\{ showBackButton: false \}\)/)
  assert.match(window, /header\.pack_start\(revealButton\)/)
  assert.match(window, /path\.append\(back\)/)
  assert.match(window, /path\.append\(location\)/)
  assert.match(window, /new Adw\.OverlaySplitView/)
  assert.match(window, /sidebar-show-symbolic/)
  assert.match(window, /Hide settings navigation/)
  assert.match(window, /Show settings navigation/)
  assert.match(window, /sidebarHeader\.set_title_widget\(brandTitle\)/)
  assert.match(window, /const sidebarHeader = new Adw\.HeaderBar\(\)/)
  assert.doesNotMatch(window, /hyprshelld-settings-brand-icon/)
  const domainTitle = window.slice(
    window.indexOf("function domainTitleBlock"),
    window.indexOf("function pageFrame"),
  )
  assert.doesNotMatch(domainTitle, /hyprshelld-settings-breadcrumb/)
})

test("Settings resolves every icon through the active GTK icon theme", () => {
  const window = readFileSync(
    join(projectRoot, "src", "settings", "SettingsWindow.tsx"),
    "utf8",
  )
  const icons = readFileSync(
    join(projectRoot, "src", "settings", "icons.ts"),
    "utf8",
  )
  const home = readFileSync(
    join(projectRoot, "src", "settings", "pages", "home.tsx"),
    "utf8",
  )
  assert.match(icons, /Gtk\.IconTheme\.get_for_display\(display\)/)
  assert.match(icons, /theme\.has_icon\(name\)/)
  assert.match(icons, /theme\.connect\("changed", refresh\)/)
  assert.match(icons, /theme\.disconnect\(changed\)/)
  assert.match(icons, /"panel"/)
  assert.match(icons, /"appearance"/)
  assert.match(window, /const icon = themedImage\(iconName\)/)
  assert.match(window, /row\.add_prefix\(themedImage\(page\.iconName\)\)/)
  assert.match(window, /child: themedImage\("go-previous-symbolic"\)/)
  assert.match(window, /child: themedImage\("sidebar-show-symbolic"\)/)
  assert.match(home, /row\.add_prefix\(themedImage\(iconName\)\)/)
  assert.doesNotMatch(window, /new Gtk\.Image\(\{ iconName/)
  assert.doesNotMatch(home, /new Gtk\.Image\(\{ iconName/)
})

test("Themes exposes only implemented Ghostty ownership modes", () => {
  const source = readFileSync(
    join(projectRoot, "src", "settings", "pages", "themes.tsx"),
    "utf8",
  )
  assert.match(source, /\["App Default", "HyprShelld Colors"\]/)
  assert.match(
    source,
    /\["theme", "applications", "ghostty", "mode"\]/,
  )
  assert.doesNotMatch(source, /Ghostty Fluid Glass|Custom Ghostty Material/)
})

test("the Dash Panel page includes the live geometry preview", () => {
  const factories = readFileSync(
    join(projectRoot, "src", "settings", "pages", "index.ts"),
    "utf8",
  )
  const page = readFileSync(
    join(projectRoot, "src", "settings", "pages", "dashPanel.tsx"),
    "utf8",
  )
  assert.match(factories, /"dash-panel": \(\) => buildDashPanelPage\(\)/)
  assert.match(page, /createDashPanelPreview\(\)/)
  assert.match(page, /preview\.update\(\{/)
})

test("no sidebar group is larger than can be scanned at a glance", () => {
  for (const group of SETTINGS_GROUPS) {
    const members = SETTINGS_PAGES.filter(
      (page) => page.parent === undefined && page.group === group.id,
    )
    assert.ok(
      members.length <= 6,
      `group "${group.id}" has ${members.length} entries; split it`,
    )
  }
})

test("page titles are Title Case and descriptions are sentence case", () => {
  const small = new Set([
    "a", "an", "the", "and", "or", "of", "on", "to", "in", "at", "for", "with",
  ])
  for (const page of SETTINGS_PAGES) {
    const words = page.title.split(" ")
    words.forEach((word, index) => {
      if (word.length === 0) return
      if (index > 0 && small.has(word.toLowerCase())) return
      if (!/^[A-Za-z]/.test(word)) return
      assert.equal(
        word[0],
        word[0].toUpperCase(),
        `"${page.title}" is not Title Case`,
      )
    })
    if (page.description) {
      assert.equal(
        page.description.endsWith("."),
        false,
        `"${page.id}" description ends with a period`,
      )
      assert.ok(
        page.description.length <= 60,
        `"${page.id}" description is ${page.description.length} characters; keep it under 60`,
      )
    }
  }
})

test("the Dash Panel page wires the animation controls to the right paths", () => {
  const source = readFileSync(
    join(projectRoot, "src", "settings", "pages", "dashPanel.tsx"),
    "utf8",
  )
  // Anchoring is a panel record field and carries the panel identity.
  assert.match(source, /write\(panelPath\("anchoring"\), anchoring\.get_active\(\)\)/)
  // The motion controls edit the shell-wide section — no panel identity —
  // and the slider bounds come from the same constants validation enforces.
  assert.match(source, /change\(\["animations", "enabled"\], animate\.get_active\(\)\)/)
  assert.match(source, /change\(\["animations", "durationMs"\], Math\.round\(speedScale\.get_value\(\)\)\)/)
  assert.match(source, /lower: MIN_ANIMATION_DURATION_MS/)
  assert.match(source, /upper: MAX_ANIMATION_DURATION_MS/)
  // Right means faster: the scale stores a duration and must be inverted.
  assert.match(source, /inverted: true/)
})
