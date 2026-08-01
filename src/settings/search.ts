// Settings search.
//
// Built from the same descriptors the sidebar is built from, so the two cannot
// drift: a page absent from the registry has no sidebar row AND no search hit,
// by shared fate rather than by a second index kept in step by hand.
//
// Search is what makes organising by effect safe. The sidebar never shows a
// mechanism name — no "dwindle", no "gaps_in", no "windowrulev2" — but a reader
// who arrives knowing one still lands on the page that sets it, because those
// names are carried as keywords.

import {
  trailOf,
  type SettingsPageDescriptor,
  type RegistryView,
} from "./registry.ts"

export interface SearchHit {
  readonly page: SettingsPageDescriptor
  /** Breadcrumb for the hit, e.g. "Appearance › Animations". */
  readonly path: string
  readonly score: number
}

const TITLE_PREFIX = 100
const TITLE_SUBSTRING = 60
const DESCRIPTION_SUBSTRING = 40
const KEYWORD_EXACT = 30
const KEYWORD_SUBSTRING = 20

function scorePage(page: SettingsPageDescriptor, query: string): number {
  const title = page.title.toLowerCase()
  if (title.startsWith(query)) return TITLE_PREFIX
  if (title.includes(query)) return TITLE_SUBSTRING

  let best = 0
  for (const keyword of page.keywords ?? []) {
    const term = keyword.toLowerCase()
    if (term === query) best = Math.max(best, KEYWORD_EXACT)
    else if (term.includes(query)) best = Math.max(best, KEYWORD_SUBSTRING)
  }
  if (best > 0) return best

  if (page.description && page.description.toLowerCase().includes(query)) {
    return DESCRIPTION_SUBSTRING
  }
  return 0
}

export function searchSettings(
  pages: readonly SettingsPageDescriptor[],
  rawQuery: string,
  view: RegistryView = {},
): readonly SearchHit[] {
  const query = rawQuery.trim().toLowerCase()
  if (query.length === 0) return Object.freeze([])

  const hits: SearchHit[] = []
  for (const page of pages) {
    if (page.status !== "ready" && view.includePlanned !== true) continue
    const score = scorePage(page, query)
    if (score === 0) continue
    hits.push({
      page,
      path: trailOf(pages, page.id)
        .map(({ title }) => title)
        .join(" › "),
      score,
    })
  }

  // Ties keep declaration order, so results stay stable between keystrokes.
  hits.sort((left, right) => right.score - left.score)
  return Object.freeze(hits)
}
