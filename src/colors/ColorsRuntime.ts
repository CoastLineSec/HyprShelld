import { builtinPalette } from "./catalog.ts"
import { validateBundle } from "./validation.ts"
import type {
  ColorsConfig,
  ColorsServiceStatus,
  ColorsSnapshot,
} from "./types.ts"

export class ColorsRuntime {
  private generation = 0
  private current: ColorsServiceStatus | null = null

  get status(): ColorsServiceStatus {
    return this.current ?? Object.freeze({
      state: "unavailable",
      source: Object.freeze({ kind: "builtin" as const, id: "coastline" as const }),
      snapshot: null,
      darkValid: false,
      lightValid: false,
      fallbackReason: "not-configured",
      lastErrorCode: null,
    })
  }

  configure(configuration: ColorsConfig): Readonly<{
    status: ColorsServiceStatus
    published: boolean
  }> {
    const bundle = builtinPalette(configuration.source.id)
    const validation = validateBundle(bundle)
    if (!validation.dark.valid || !validation.light.valid) {
      throw new Error(`Built-in palette ${configuration.source.id} is invalid`)
    }

    const previous = this.current?.snapshot
    const published =
      previous?.bundle.generationFingerprint !== bundle.generationFingerprint
    if (published) this.generation += 1

    const snapshot: ColorsSnapshot = Object.freeze({
      serviceGeneration: published
        ? this.generation
        : (previous?.serviceGeneration ?? this.generation),
      bundle,
    })
    this.current = Object.freeze({
      state: "published",
      source: Object.freeze({ ...configuration.source }),
      snapshot,
      darkValid: true,
      lightValid: true,
      fallbackReason: null,
      lastErrorCode: null,
    })
    return Object.freeze({ status: this.current, published })
  }
}
