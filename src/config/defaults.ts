import {
  CURRENT_CONFIG_VERSION,
  type HgsConfig,
} from "./types.ts"

export const DEFAULT_CONFIG: HgsConfig = Object.freeze({
  version: CURRENT_CONFIG_VERSION,
  diagnostics: Object.freeze({
    level: "info",
  }),
  fluidGlass: Object.freeze({
    enabled: false,
    material: Object.freeze({
      glassLevel: 0.5,
      tintEnabled: true,
      tintColor: "#DCEBFF",
    }),
  }),
})
