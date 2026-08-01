// The Settings page registry.
//
// Pages are declared as data and validated before anything is rendered. The
// abandoned implementation had no validator: a page whose source could not be
// resolved rendered a blank content area with no explanation. Rejecting a bad
// declaration with a readable reason is cheap here and expensive to retrofit.
//
// The descriptor carries no code on purpose. Enhancement settings will live in
// this same registry, contributed by manifests that must never execute inside
// Settings — so the shape a first-party page uses is the shape a third-party
// one will use, minus the factory that only first-party code supplies.

export interface SettingsGroupDescriptor {
  readonly id: string
  readonly title: string
}

export interface SettingsPageDescriptor {
  readonly id: string
  readonly title: string
  readonly group: string
  readonly iconName: string
  readonly description?: string
}

export interface RegistryProblem {
  readonly code:
    | "empty-group-id"
    | "empty-group-title"
    | "duplicate-group-id"
    | "empty-page-id"
    | "empty-page-title"
    | "empty-page-icon"
    | "duplicate-page-id"
    | "unknown-group"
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
): RegistryValidation {
  const problems: RegistryProblem[] = []
  const groupIds = new Set<string>()

  for (const group of groups) {
    if (!ID_PATTERN.test(group.id)) {
      problems.push({
        code: "empty-group-id",
        subject: group.id,
        message: "group id must be lower-case words separated by - or /",
      })
      continue
    }
    if (group.title.trim().length === 0) {
      problems.push({
        code: "empty-group-title",
        subject: group.id,
        message: "group title must not be empty",
      })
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
    if (!groupIds.has(page.group)) {
      problems.push({
        code: "unknown-group",
        subject: page.id,
        message: `page references group "${page.group}", which is not declared`,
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

// Sidebar rows in declaration order, grouped but FLAT — depth comes from
// drill-in pages, never from collapsible sidebar sections. Groups with no
// visible page contribute no heading.
export type SidebarRow =
  | { readonly kind: "heading"; readonly title: string }
  | { readonly kind: "page"; readonly page: SettingsPageDescriptor }

export function sidebarRows(
  groups: readonly SettingsGroupDescriptor[],
  pages: readonly SettingsPageDescriptor[],
): readonly SidebarRow[] {
  const rows: SidebarRow[] = []
  for (const group of groups) {
    const members = pages.filter((page) => page.group === group.id)
    if (members.length === 0) continue
    rows.push({ kind: "heading", title: group.title })
    for (const page of members) rows.push({ kind: "page", page })
  }
  return Object.freeze(rows)
}
