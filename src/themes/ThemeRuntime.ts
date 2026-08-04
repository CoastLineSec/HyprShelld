import { shellStylesheet, themeFingerprint } from "./stylesheet.ts"
import { ThemeTargetManager } from "./adapters/ThemeTargetManager.ts"
import type { ThemeTargetRequest } from "./adapters/types.ts"
import type {
  ThemePresentation,
  ThemeServiceConfiguration,
  ThemeServiceStatus,
} from "./types.ts"

export class ThemeRuntime {
  private generation = 0
  private current: ThemeServiceStatus | null = null
  private readonly targets: ThemeTargetManager

  constructor(targets = new ThemeTargetManager([])) {
    this.targets = targets
  }

  get status(): ThemeServiceStatus | null {
    return this.current
  }

  async configure(configuration: ThemeServiceConfiguration): Promise<Readonly<{
    status: ThemeServiceStatus
    published: boolean
  }>> {
    const { theme, palette, globalFluidGlassEnabled } = configuration
    const scheme = palette?.schemes[theme.variant] ?? null
    const colorsRequested = theme.enabled && theme.shell.colors
    const stylesheet = colorsRequested && scheme
      ? shellStylesheet(scheme)
      : ""
    const state = !colorsRequested
      ? "native" as const
      : scheme
        ? "palette" as const
        : "degraded" as const
    const fallbackReason = !theme.enabled
      ? "theme-disabled" as const
      : !theme.shell.colors
        ? "shell-colors-disabled" as const
        : !scheme
          ? "palette-unavailable" as const
          : null
    const fluidGlassEnabled =
      theme.enabled && theme.shell.fluidGlass && globalFluidGlassEnabled
    const fingerprint = themeFingerprint([
      state,
      theme.variant,
      palette?.generationFingerprint ?? "native",
      stylesheet,
      String(fluidGlassEnabled),
      fallbackReason ?? "none",
    ])
    const published =
      this.current?.presentation.generationFingerprint !== fingerprint
    if (published) this.generation += 1

    const presentation: ThemePresentation = Object.freeze({
      state,
      generation: published
        ? this.generation
        : (this.current?.presentation.generation ?? this.generation),
      generationFingerprint: fingerprint,
      variant: theme.variant,
      paletteId: colorsRequested && palette ? palette.paletteId : null,
      stylesheet,
      fluidGlassEnabled,
      fallbackReason,
    })
    const targetRequest: ThemeTargetRequest = Object.freeze({
      themeEnabled: theme.enabled,
      requestedMode: theme.applications.ghostty.mode,
      variant: theme.variant,
      paletteId: palette?.paletteId ?? null,
      generationFingerprint: palette?.generationFingerprint ?? null,
      colors: scheme,
      terminal: palette?.terminal[theme.variant] ?? null,
    })
    const targets = await this.targets.apply(new Map([
      ["ghostty" as const, targetRequest],
    ]))
    this.current = Object.freeze({
      state,
      configured: Object.freeze({
        enabled: theme.enabled,
        variant: theme.variant,
        shell: Object.freeze({ ...theme.shell }),
        applications: Object.freeze({
          ghostty: Object.freeze({ ...theme.applications.ghostty }),
        }),
      }),
      presentation,
      targets,
      lastErrorCode: null,
    })
    return Object.freeze({ status: this.current, published })
  }
}
