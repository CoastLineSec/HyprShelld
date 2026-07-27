export interface ConfigEnvironment {
  readonly XDG_CONFIG_HOME?: string
  readonly HOME?: string
}

export function resolveConfigPath(environment: ConfigEnvironment): string {
  const xdgConfigHome = environment.XDG_CONFIG_HOME?.trim()
  if (xdgConfigHome) {
    return `${xdgConfigHome.replace(/\/+$/, "")}/hyprglassshell/config.json`
  }

  const home = environment.HOME?.trim()
  if (!home) {
    throw new Error("HOME is unavailable and XDG_CONFIG_HOME is not set")
  }
  return `${home.replace(/\/+$/, "")}/.config/hyprglassshell/config.json`
}
