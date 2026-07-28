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

/**
 * Numeric material bounds. These mirror the renderer's own validation
 * (`HyprFluidGlass/src/v2/model/Material.cpp`), which hard-rejects an entire
 * material when any field is out of range — so a value accepted here is a
 * value the compositor will accept.
 */
const MATERIAL_RANGES: Readonly<Record<string, readonly [number, number]>> =
  Object.freeze({
    glassLevel: [0, 1],
    blurLevel: [0, 1],
    tintLevel: [0, 1],
    refraction: [0, 200],
    rimBand: [0, 200],
    bevel: [0, 200],
    rimWidth: [0, 50],
    highlight: [0, 2],
    shadow: [0, 2],
    lightAngle: [0, 360],
    specular: [0, 2],
    chroma: [0, 1],
    edgeDepth: [0, 2],
    lens: [0, 1],
    lensBand: [0, 200],
    gloss: [0, 2],
  })

/** Material fields that accept null as "derive from the glass level". */
const NULLABLE_LEVELS = new Set(["blurLevel", "tintLevel"])

function readMaterialNumber(
  material: Record<string, unknown>,
  key: string,
  fallback: number | null,
  diagnostics: ConfigDiagnostic[],
): number | null {
  const raw = material[key]
  if (raw === undefined) return fallback
  if (raw === null && NULLABLE_LEVELS.has(key)) return null

  const [minimum, maximum] = MATERIAL_RANGES[key]
  if (
    typeof raw === "number" &&
    Number.isFinite(raw) &&
    raw >= minimum &&
    raw <= maximum
  ) {
    return raw
  }
  diagnostics.push({
    severity: "error",
    code: "invalid-field",
    path: `fluidGlass.material.${key}`,
    message:
      `Expected a finite number from ${minimum} to ${maximum}` +
      (NULLABLE_LEVELS.has(key) ? " or null" : "") +
      "; default was used",
  })
  return fallback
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
  const defaultMaterial = DEFAULT_CONFIG.fluidGlass.material
  const numbers = new Map<string, number | null>(
    Object.keys(MATERIAL_RANGES).map((key) => [
      key,
      defaultMaterial[key as keyof typeof defaultMaterial] as number | null,
    ]),
  )
  let lightMode = defaultMaterial.lightMode
  let tintColor = defaultMaterial.tintColor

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
            new Set([
              ...Object.keys(MATERIAL_RANGES),
              "lightMode",
              "tintColor",
            ]),
            "fluidGlass.material",
            diagnostics,
          )
          for (const key of Object.keys(MATERIAL_RANGES)) {
            numbers.set(
              key,
              readMaterialNumber(
                material,
                key,
                numbers.get(key) ?? null,
                diagnostics,
              ),
            )
          }
          if (typeof material.lightMode === "boolean") {
            lightMode = material.lightMode
          } else if (material.lightMode !== undefined) {
            diagnostics.push({
              severity: "error",
              code: "invalid-field",
              path: "fluidGlass.material.lightMode",
              message: "Expected a boolean; default was used",
            })
          }
          // null keeps the calibrated neutral veil, which is the default and
          // the only value guaranteed to preserve the reference brightness.
          if (material.tintColor === null) {
            tintColor = null
          } else if (
            typeof material.tintColor === "string" &&
            COLOR.test(material.tintColor)
          ) {
            tintColor = material.tintColor.toUpperCase()
          } else if (material.tintColor !== undefined) {
            diagnostics.push({
              severity: "error",
              code: "invalid-field",
              path: "fluidGlass.material.tintColor",
              message:
                "Expected a six-digit hexadecimal color or null; default was used",
            })
          }
        }
      }
    }
  }

  const required = (key: string): number =>
    numbers.get(key) ??
    (defaultMaterial[key as keyof typeof defaultMaterial] as number)

  const effective = freezeConfig({
    version: CURRENT_CONFIG_VERSION,
    diagnostics: { level },
    fluidGlass: {
      enabled,
      material: {
        glassLevel: required("glassLevel"),
        blurLevel: numbers.get("blurLevel") ?? null,
        tintLevel: numbers.get("tintLevel") ?? null,
        lightMode,
        tintColor,
        refraction: required("refraction"),
        rimBand: required("rimBand"),
        bevel: required("bevel"),
        rimWidth: required("rimWidth"),
        highlight: required("highlight"),
        shadow: required("shadow"),
        lightAngle: required("lightAngle"),
        specular: required("specular"),
        chroma: required("chroma"),
        edgeDepth: required("edgeDepth"),
        lens: required("lens"),
        lensBand: required("lensBand"),
        gloss: required("gloss"),
      },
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
