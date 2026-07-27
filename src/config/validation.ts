import { DEFAULT_CONFIG } from "./defaults.ts"
import {
  CURRENT_CONFIG_VERSION,
  type ConfigDiagnostic,
  type ConfigValidity,
  type HgsConfig,
} from "./types.ts"

const LOG_LEVELS = new Set(["debug", "info", "warning", "error"])
const COLOR = /^#[0-9A-Fa-f]{6}$/

function isObject(value: unknown): value is Record<string, unknown> {
  return (
    typeof value === "object" &&
    value !== null &&
    !Array.isArray(value)
  )
}

function freezeConfig(config: HgsConfig): HgsConfig {
  return Object.freeze({
    version: config.version,
    diagnostics: Object.freeze({ ...config.diagnostics }),
    fluidGlass: Object.freeze({
      enabled: config.fluidGlass.enabled,
      material: Object.freeze({ ...config.fluidGlass.material }),
    }),
  })
}

function unknownFields(
  value: Record<string, unknown>,
  allowed: ReadonlySet<string>,
  path: string,
  diagnostics: ConfigDiagnostic[],
): void {
  for (const key of Object.keys(value)) {
    if (!allowed.has(key)) {
      diagnostics.push({
        severity: "warning",
        code: "unknown-field",
        path: path ? `${path}.${key}` : key,
        message: "Unknown configuration field was ignored",
      })
    }
  }
}

export interface ValidationResult {
  readonly validity: ConfigValidity
  readonly effective: HgsConfig
  readonly diagnostics: readonly ConfigDiagnostic[]
  readonly parsed: Readonly<Record<string, unknown>> | null
}

export function validateConfigDocument(value: unknown): ValidationResult {
  const diagnostics: ConfigDiagnostic[] = []
  if (!isObject(value)) {
    return {
      validity: "invalid",
      effective: DEFAULT_CONFIG,
      diagnostics: [
        {
          severity: "error",
          code: "wrong-root-type",
          path: "",
          message: "Configuration root must be a JSON object",
        },
      ],
      parsed: null,
    }
  }

  const version = value.version
  if (!Number.isInteger(version) || typeof version !== "number") {
    return {
      validity: "invalid",
      effective: DEFAULT_CONFIG,
      diagnostics: [
        {
          severity: "error",
          code: "invalid-version",
          path: "version",
          message: `Configuration version must be ${CURRENT_CONFIG_VERSION}`,
        },
      ],
      parsed: value,
    }
  }
  if (version > CURRENT_CONFIG_VERSION) {
    return {
      validity: "unsupported",
      effective: DEFAULT_CONFIG,
      diagnostics: [
        {
          severity: "error",
          code: "unsupported-version",
          path: "version",
          message: `Configuration version ${version} is newer than supported version ${CURRENT_CONFIG_VERSION}`,
        },
      ],
      parsed: value,
    }
  }
  if (version < CURRENT_CONFIG_VERSION) {
    return {
      validity: "invalid",
      effective: DEFAULT_CONFIG,
      diagnostics: [
        {
          severity: "error",
          code: "migration-required",
          path: "version",
          message: `Configuration version ${version} requires a migration that is not implemented`,
        },
      ],
      parsed: value,
    }
  }

  unknownFields(
    value,
    new Set(["version", "diagnostics", "fluidGlass"]),
    "",
    diagnostics,
  )

  let level = DEFAULT_CONFIG.diagnostics.level
  if (value.diagnostics !== undefined) {
    if (!isObject(value.diagnostics)) {
      diagnostics.push({
        severity: "error",
        code: "invalid-field",
        path: "diagnostics",
        message: "Expected an object; defaults were used",
      })
    } else {
      unknownFields(
        value.diagnostics,
        new Set(["level"]),
        "diagnostics",
        diagnostics,
      )
      if (
        typeof value.diagnostics.level === "string" &&
        LOG_LEVELS.has(value.diagnostics.level)
      ) {
        level = value.diagnostics.level as HgsConfig["diagnostics"]["level"]
      } else if (value.diagnostics.level !== undefined) {
        diagnostics.push({
          severity: "error",
          code: "invalid-field",
          path: "diagnostics.level",
          message: "Expected debug, info, warning, or error; default was used",
        })
      }
    }
  }

  let enabled = DEFAULT_CONFIG.fluidGlass.enabled
  let glassLevel = DEFAULT_CONFIG.fluidGlass.material.glassLevel
  let tintEnabled = DEFAULT_CONFIG.fluidGlass.material.tintEnabled
  let tintColor = DEFAULT_CONFIG.fluidGlass.material.tintColor

  if (value.fluidGlass !== undefined) {
    if (!isObject(value.fluidGlass)) {
      diagnostics.push({
        severity: "error",
        code: "invalid-field",
        path: "fluidGlass",
        message: "Expected an object; defaults were used",
      })
    } else {
      unknownFields(
        value.fluidGlass,
        new Set(["enabled", "material"]),
        "fluidGlass",
        diagnostics,
      )
      if (typeof value.fluidGlass.enabled === "boolean") {
        enabled = value.fluidGlass.enabled
      } else if (value.fluidGlass.enabled !== undefined) {
        diagnostics.push({
          severity: "error",
          code: "invalid-field",
          path: "fluidGlass.enabled",
          message: "Expected a boolean; default was used",
        })
      }

      const material = value.fluidGlass.material
      if (material !== undefined) {
        if (!isObject(material)) {
          diagnostics.push({
            severity: "error",
            code: "invalid-field",
            path: "fluidGlass.material",
            message: "Expected an object; defaults were used",
          })
        } else {
          unknownFields(
            material,
            new Set(["glassLevel", "tintEnabled", "tintColor"]),
            "fluidGlass.material",
            diagnostics,
          )
          if (
            typeof material.glassLevel === "number" &&
            Number.isFinite(material.glassLevel) &&
            material.glassLevel >= 0 &&
            material.glassLevel <= 1
          ) {
            glassLevel = material.glassLevel
          } else if (material.glassLevel !== undefined) {
            diagnostics.push({
              severity: "error",
              code: "invalid-field",
              path: "fluidGlass.material.glassLevel",
              message: "Expected a finite number from 0 to 1; default was used",
            })
          }
          if (typeof material.tintEnabled === "boolean") {
            tintEnabled = material.tintEnabled
          } else if (material.tintEnabled !== undefined) {
            diagnostics.push({
              severity: "error",
              code: "invalid-field",
              path: "fluidGlass.material.tintEnabled",
              message: "Expected a boolean; default was used",
            })
          }
          if (
            typeof material.tintColor === "string" &&
            COLOR.test(material.tintColor)
          ) {
            tintColor = material.tintColor.toUpperCase()
          } else if (material.tintColor !== undefined) {
            diagnostics.push({
              severity: "error",
              code: "invalid-field",
              path: "fluidGlass.material.tintColor",
              message: "Expected a six-digit hexadecimal color; default was used",
            })
          }
        }
      }
    }
  }

  const effective = freezeConfig({
    version: CURRENT_CONFIG_VERSION,
    diagnostics: { level },
    fluidGlass: {
      enabled,
      material: { glassLevel, tintEnabled, tintColor },
    },
  })
  return {
    validity: diagnostics.some(({ severity }) => severity === "error")
      ? "recovered"
      : "valid",
    effective,
    diagnostics: Object.freeze(diagnostics),
    parsed: value,
  }
}
