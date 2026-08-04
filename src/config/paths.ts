export interface ConfigEnvironment {
  readonly XDG_CONFIG_HOME?: string
  readonly HOME?: string
}

function configRoot(environment: ConfigEnvironment): string {
  const xdgConfigHome = environment.XDG_CONFIG_HOME?.trim()
  if (xdgConfigHome) {
    return xdgConfigHome.replace(/\/+$/, "")
  }

  const home = environment.HOME?.trim()
  if (!home) {
    throw new Error("HOME is unavailable and XDG_CONFIG_HOME is not set")
  }
  return `${home.replace(/\/+$/, "")}/.config`
}

export function resolveConfigPath(environment: ConfigEnvironment): string {
  return `${configRoot(environment)}/hyprshelld/config.json`
}

export function resolveLegacyConfigPath(
  environment: ConfigEnvironment,
): string {
  return `${configRoot(environment)}/hyprglassshell/config.json`
}

/**
 * Uses the former product path only when the canonical path does not exist.
 * The fallback is read in place so a product rename never rewrites or removes
 * a user-owned configuration file without an explicit migration.
 */
export function selectConfigPath(
  environment: ConfigEnvironment,
  exists: (path: string) => boolean,
): string {
  const current = resolveConfigPath(environment)
  if (exists(current)) return current

  const legacy = resolveLegacyConfigPath(environment)
  return exists(legacy) ? legacy : current
}
