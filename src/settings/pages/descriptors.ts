import type {
  SettingsGroupDescriptor,
  SettingsPageDescriptor,
} from "../registry.ts"

// First-party pages, as pure data.
//
// Kept separate from the factories so the declared set can be validated
// without pulling in GTK — and so it reads the same way a third-party
// enhancement manifest will, which is also data and also never code.
//
// Only pages whose settings actually exist belong here. An empty destination
// is worse than an absent one: it implies the setting is somewhere and the
// reader simply has not found it.
export const SETTINGS_GROUPS: readonly SettingsGroupDescriptor[] =
  Object.freeze([
    { id: "shell", title: "Shell" },
    { id: "system", title: "System" },
  ])

export const SETTINGS_PAGES: readonly SettingsPageDescriptor[] = Object.freeze([
  {
    id: "overview",
    title: "Overview",
    group: "shell",
    iconName: "view-reveal-symbolic",
    description: "What the shell is doing right now",
  },
  {
    id: "general",
    title: "General",
    group: "shell",
    iconName: "preferences-system-symbolic",
    description: "Appearance and diagnostics",
  },
  {
    id: "about",
    title: "About",
    group: "system",
    iconName: "help-about-symbolic",
    description: "Version and locations",
  },
])
