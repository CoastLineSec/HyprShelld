// The Settings page registry.
//
// Pages are declared as data and validated before anything is rendered. A page
// whose source cannot be resolved must be reported rather than rendered blank,
// so a bad declaration fails with a readable reason instead of an empty pane.
//
// The descriptor carries no code on purpose. Enhancement settings will live in
// this same registry, contributed by manifests that must never execute inside
// Settings — so the shape a first-party page uses is the shape a third-party
// one will use, minus the factory that only first-party code supplies.
//
// Two structural rules are enforced here rather than left to convention:
//
//   * Navigation is at most two levels deep. A page either belongs to a sidebar
//     group or drills in from exactly one parent, never both, and a parent can
//     never itself be a child. Depth beyond that cannot be represented, which
//     is what keeps the sidebar flat.
//   * A page that is declared but not built is `planned`. It reserves its place
//     in the taxonomy without being shown, because a category that opens onto
//     nothing is worse than one a reader has not found yet.

export interface SettingsGroupDescriptor {
  readonly id: string
  /**
   * The sidebar heading.
   *
   * An empty title pins its pages to the top of the sidebar with no heading
   * above them. At most one group may do this, so an accidentally blank title
   * is reported rather than silently dropping a heading.
   */
  readonly title: string
}

export type SettingsPageStatus = "ready" | "planned"

export interface SettingsPageDescriptor {
  readonly id: string
  readonly title: string
  readonly iconName: string
  readonly status: SettingsPageStatus
  /** The sidebar group. Top-level pages only; a drill-in inherits its parent's. */
  readonly group?: string
  /** The page this one drills in from. Absent for a top-level page. */
  readonly parent?: string
  readonly description?: string
  /**
   * Extra search terms.
   *
   * Deliberately includes the mechanism names a reader may arrive with —
   * "dwindle", "gaps_in", "windowrule" — even though no page displays them.
   * Organising by effect hides the mechanism from the sidebar; this keeps it
   * findable for someone who already knows it.
   */
  readonly keywords?: readonly string[]
}

export interface RegistryProblem {
  readonly code:
    | "empty-group-id"
    | "duplicate-group-title"
    | "duplicate-group-id"
    | "empty-page-id"
    | "empty-page-title"
    | "empty-page-icon"
    | "duplicate-page-id"
    | "unknown-group"
    | "missing-group"
    | "unexpected-group"
    | "unknown-parent"
    | "self-parent"
  | "ready-under-planned"
  | "ready-without-content"
    | "nested-parent"
    | "empty-registry"
  readonly subject: string
  readonly message: string
}

export interface RegistryValidation {
  readonly ok: boolean
  readonly problems: readonly RegistryProblem[]
}

const ID_PATTERN = /^[a-z0-9]+(?:[-/][a-z0-9]+)*$/

export function validateSettingsRegistry(
  groups: readonly SettingsGroupDescriptor[],
  pages: readonly SettingsPageDescriptor[],
  hasFactory: (id: string) => boolean = () => true,
): RegistryValidation {
  const problems: RegistryProblem[] = []
  const groupIds = new Set<string>()
  let headless = 0

  for (const group of groups) {
    if (!ID_PATTERN.test(group.id)) {
      problems.push({
        code: "empty-group-id",
        subject: group.id,
        message: "group id must be lower-case words separated by - or /",
      })
      continue
    }
    if (group.title.length === 0) {
      headless += 1
      if (headless > 1) {
        problems.push({
          code: "duplicate-group-title",
          subject: group.id,
          message:
            "only one group may have an empty title; the rest need a heading",
        })
      }
    }
    if (groupIds.has(group.id)) {
      problems.push({
        code: "duplicate-group-id",
        subject: group.id,
        message: "group ids must be unique",
      })
      continue
    }
    groupIds.add(group.id)
  }

  const pageIds = new Set<string>()
  for (const page of pages) {
    if (!ID_PATTERN.test(page.id)) {
      problems.push({
        code: "empty-page-id",
        subject: page.id,
        message: "page id must be lower-case words separated by - or /",
      })
      continue
    }
    if (page.title.trim().length === 0) {
      problems.push({
        code: "empty-page-title",
        subject: page.id,
        message: "page title must not be empty",
      })
    }
    if (page.iconName.trim().length === 0) {
      problems.push({
        code: "empty-page-icon",
        subject: page.id,
        message: "page icon name must not be empty",
      })
    }
    if (pageIds.has(page.id)) {
      problems.push({
        code: "duplicate-page-id",
        subject: page.id,
        message: "page ids must be unique",
      })
      continue
    }
    pageIds.add(page.id)

    if (page.parent === undefined) {
      if (page.group === undefined) {
        problems.push({
          code: "missing-group",
          subject: page.id,
          message: "a top-level page must declare a group",
        })
      } else if (!groupIds.has(page.group)) {
        problems.push({
          code: "unknown-group",
          subject: page.id,
          message: `page references group "${page.group}", which is not declared`,
        })
      }
      continue
    }

    if (page.group !== undefined) {
      problems.push({
        code: "unexpected-group",
        subject: page.id,
        message:
          "a drill-in page must not declare a group; it inherits its parent's",
      })
    }
  }

  // Parents are resolved in a second pass so declaration order does not matter.
  for (const page of pages) {
    // A ready page must render something real: a factory-built pane or a
    // landing page over ready children. A "ready" placeholder is a lie the
    // old validator let through.
    if (
      page.status === "ready" &&
      !hasFactory(page.id) &&
      !pages.some(
        (child) => child.parent === page.id && child.status === "ready",
      )
    ) {
      problems.push({
        code: "ready-without-content",
        subject: page.id,
        message:
          "a ready page needs a page factory or at least one ready child",
      })
    }
    if (page.parent === undefined) continue
    if (page.parent === page.id) {
      problems.push({
        code: "self-parent",
        subject: page.id,
        message: "a page cannot drill in from itself",
      })
      continue
    }
    const parent = pages.find(({ id }) => id === page.parent)
    if (parent && page.status === "ready" && parent.status === "planned") {
      // A hidden parent has no sidebar row and no landing page, so its ready
      // child is unreachable — exactly how Diagnostics went missing.
      problems.push({
        code: "ready-under-planned",
        subject: page.id,
        message:
          `ready page is unreachable behind planned parent "${page.parent}"`,
      })
    }
    if (!parent) {
      problems.push({
        code: "unknown-parent",
        subject: page.id,
        message: `page drills in from "${page.parent}", which is not declared`,
      })
      continue
    }
    // Rejecting a parent that is itself a child caps depth at two, and a cycle
    // is unreachable once every chain is that short.
    if (parent.parent !== undefined) {
      problems.push({
        code: "nested-parent",
        subject: page.id,
        message: `page drills in from "${page.parent}", which is itself a drill-in; navigation is at most two levels deep`,
      })
    }
  }

  if (pages.length === 0) {
    problems.push({
      code: "empty-registry",
      subject: "registry",
      message: "at least one page must be declared",
    })
  }

  return { ok: problems.length === 0, problems: Object.freeze(problems) }
}

export interface RegistryView {
  /** Include pages that are declared but not built. Development only. */
  readonly includePlanned?: boolean
}

function visible(
  page: SettingsPageDescriptor,
  view: RegistryView,
): boolean {
  return page.status === "ready" || view.includePlanned === true
}

/** The pages that drill in from `parentId`, in declaration order. */
export function childrenOf(
  pages: readonly SettingsPageDescriptor[],
  parentId: string,
  view: RegistryView = {},
): readonly SettingsPageDescriptor[] {
  return Object.freeze(
    pages.filter((page) => page.parent === parentId && visible(page, view)),
  )
}

/** The page a given id names, or null. */
export function pageById(
  pages: readonly SettingsPageDescriptor[],
  id: string,
): SettingsPageDescriptor | null {
  return pages.find((page) => page.id === id) ?? null
}

/**
 * The breadcrumb trail for a page, outermost first.
 *
 * One or two entries, because navigation is at most two levels deep.
 */
export function trailOf(
  pages: readonly SettingsPageDescriptor[],
  id: string,
): readonly SettingsPageDescriptor[] {
  const page = pageById(pages, id)
  if (!page) return Object.freeze([])
  if (page.parent === undefined) return Object.freeze([page])
  const parent = pageById(pages, page.parent)
  return Object.freeze(parent ? [parent, page] : [page])
}

/**
 * The location above a page title, excluding the page currently being shown.
 *
 * A trailing separator makes the distinction between location and current page
 * explicit: `System / Advanced /` sits above the `Diagnostics` title.
 */
export function breadcrumbOf(
  groups: readonly SettingsGroupDescriptor[],
  pages: readonly SettingsPageDescriptor[],
  id: string,
): string | null {
  const page = pageById(pages, id)
  if (!page) return null
  const trail = trailOf(pages, id)
  const top = trail[0]
  const group = groups.find(({ id: groupId }) => groupId === top?.group)
  const parts = [
    group?.title,
    ...trail.slice(0, -1).map(({ title }) => title),
  ].filter((part): part is string => Boolean(part))
  return parts.length > 0 ? `${parts.join(" / ")} /` : null
}

// Sidebar rows in declaration order, grouped but FLAT — depth comes from
// drill-in pages, never from collapsible sidebar sections. Drill-in pages never
// appear here; they are reached from their parent's landing page. A group with
// no visible page contributes no heading.
export type SidebarRow =
  | { readonly kind: "heading"; readonly title: string }
  | { readonly kind: "page"; readonly page: SettingsPageDescriptor }

export function sidebarRows(
  groups: readonly SettingsGroupDescriptor[],
  pages: readonly SettingsPageDescriptor[],
  view: RegistryView = {},
): readonly SidebarRow[] {
  const rows: SidebarRow[] = []
  for (const group of groups) {
    const members = pages.filter(
      (page) =>
        page.parent === undefined &&
        page.group === group.id &&
        visible(page, view),
    )
    if (members.length === 0) continue
    if (group.title.length > 0) rows.push({ kind: "heading", title: group.title })
    for (const page of members) rows.push({ kind: "page", page })
  }
  return Object.freeze(rows)
}
