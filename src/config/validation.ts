import { DEFAULT_CONFIG } from "./defaults.ts"
import { isBuiltinPaletteId } from "../colors/catalog.ts"
import {
  type DashPanelId,
  DEFAULT_DASH_PANEL_COLLECTION,
  DEFAULT_DASH_PANEL_FLOATING_GEOMETRY,
  DEFAULT_DASH_PANEL_MONITOR_TARGET,
  DEFAULT_DASH_PANEL_NAME,
  MAX_DASH_PANEL_FLOATING_MARGIN,
  MAX_DASH_PANEL_ROUNDNESS,
  PRIMARY_DASH_PANEL_ID,
  type DashPanelCollection,
  type DashPanelDefinition,
  type DashPanelEdge,
  type DashPanelFloatingGeometry,
  type DashPanelMonitorTarget,
} from "../dash/types.ts"
import {
  CURRENT_CONFIG_VERSION,
  MAX_ANIMATION_DURATION_MS,
  MIN_ANIMATION_DURATION_MS,
  type ConfigDiagnostic,
  type ConfigValidity,
  type HyprShelldConfig,
} from "./types.ts"
import type { ThemeConfig } from "../themes/types.ts"

const LOG_LEVELS = new Set(["debug", "info", "warning", "error"])
const COLOR = /^#[0-9A-Fa-f]{6}$/
const LEGACY_CONFIG_VERSION = 1
export const MAX_DISPLAY_NAME_LENGTH = 128

function isObject(value: unknown): value is Record<string, unknown> {
  return (
    typeof value === "object" &&
    value !== null &&
    !Array.isArray(value)
  )
}

function freezeConfig(config: HyprShelldConfig): HyprShelldConfig {
  return Object.freeze({
    version: config.version,
    diagnostics: Object.freeze({ ...config.diagnostics }),
    colors: Object.freeze({
      source: Object.freeze({ ...config.colors.source }),
    }),
    theme: Object.freeze({
      enabled: config.theme.enabled,
      variant: config.theme.variant,
      shell: Object.freeze({ ...config.theme.shell }),
      applications: Object.freeze({
        ghostty: Object.freeze({ ...config.theme.applications.ghostty }),
      }),
    }),
    fluidGlass: Object.freeze({
      enabled: config.fluidGlass.enabled,
      material: Object.freeze({ ...config.fluidGlass.material }),
    }),
    animations: Object.freeze({ ...config.animations }),
    dashPanels: Object.freeze({
      nextOrdinal: config.dashPanels.nextOrdinal,
      panels: Object.freeze(
        config.dashPanels.panels.map((panel) =>
          Object.freeze({
            ...panel,
            floatingGeometry: Object.freeze({
              margins: Object.freeze({
                ...panel.floatingGeometry.margins,
              }),
              roundness: panel.floatingGeometry.roundness,
            }),
            monitorTarget: panel.monitorTarget.mode === "all"
              ? DEFAULT_DASH_PANEL_MONITOR_TARGET
              : Object.freeze({
                  mode: "selected" as const,
                  connectors: Object.freeze([
                    ...panel.monitorTarget.connectors,
                  ]),
                }),
          })
        ),
      ),
    }),
  })
}

function readTheme(
  value: unknown,
  compatibilityVariant: ThemeConfig["variant"],
  diagnostics: ConfigDiagnostic[],
): Readonly<{ theme: ThemeConfig; invalid: boolean }> {
  if (value === undefined) {
    return Object.freeze({
      theme: Object.freeze({
        ...DEFAULT_CONFIG.theme,
        variant: compatibilityVariant,
        shell: DEFAULT_CONFIG.theme.shell,
        applications: DEFAULT_CONFIG.theme.applications,
      }),
      invalid: false,
    })
  }
  if (!isObject(value)) {
    diagnostics.push({
      severity: "error",
      code: "invalid-theme",
      path: "theme",
      message: "Expected a Theme configuration object",
    })
    return Object.freeze({ theme: DEFAULT_CONFIG.theme, invalid: true })
  }
  unknownFields(
    value,
    new Set(["enabled", "variant", "shell", "applications"]),
    "theme",
    diagnostics,
  )

  let invalid = false
  let enabled = DEFAULT_CONFIG.theme.enabled
  let variant = compatibilityVariant
  let shellColors = DEFAULT_CONFIG.theme.shell.colors
  let shellFluidGlass = DEFAULT_CONFIG.theme.shell.fluidGlass
  let ghosttyMode = DEFAULT_CONFIG.theme.applications.ghostty.mode

  if (value.enabled !== undefined) {
    if (typeof value.enabled === "boolean") enabled = value.enabled
    else {
      invalid = true
      diagnostics.push({
        severity: "error",
        code: "invalid-theme",
        path: "theme.enabled",
        message: "Expected a boolean",
      })
    }
  }
  if (value.variant !== undefined) {
    if (value.variant === "dark" || value.variant === "light") {
      variant = value.variant
    } else {
      invalid = true
      diagnostics.push({
        severity: "error",
        code: "invalid-theme",
        path: "theme.variant",
        message: "Expected dark or light",
      })
    }
  }
  if (value.shell !== undefined) {
    if (!isObject(value.shell)) {
      invalid = true
      diagnostics.push({
        severity: "error",
        code: "invalid-theme",
        path: "theme.shell",
        message: "Expected a shell theme object",
      })
    } else {
      unknownFields(
        value.shell,
        new Set(["colors", "fluidGlass"]),
        "theme.shell",
        diagnostics,
      )
      if (value.shell.colors !== undefined) {
        if (typeof value.shell.colors === "boolean") shellColors = value.shell.colors
        else {
          invalid = true
          diagnostics.push({
            severity: "error",
            code: "invalid-theme",
            path: "theme.shell.colors",
            message: "Expected a boolean",
          })
        }
      }
      if (value.shell.fluidGlass !== undefined) {
        if (typeof value.shell.fluidGlass === "boolean") {
          shellFluidGlass = value.shell.fluidGlass
        } else {
          invalid = true
          diagnostics.push({
            severity: "error",
            code: "invalid-theme",
            path: "theme.shell.fluidGlass",
            message: "Expected a boolean",
          })
        }
      }
    }
  }
  if (value.applications !== undefined) {
    if (!isObject(value.applications)) {
      invalid = true
      diagnostics.push({
        severity: "error",
        code: "invalid-theme",
        path: "theme.applications",
        message: "Expected an application theme object",
      })
    } else {
      unknownFields(
        value.applications,
        new Set(["ghostty"]),
        "theme.applications",
        diagnostics,
      )
      if (value.applications.ghostty !== undefined) {
        if (!isObject(value.applications.ghostty)) {
          invalid = true
          diagnostics.push({
            severity: "error",
            code: "invalid-theme",
            path: "theme.applications.ghostty",
            message: "Expected a Ghostty theme object",
          })
        } else {
          unknownFields(
            value.applications.ghostty,
            new Set(["mode"]),
            "theme.applications.ghostty",
            diagnostics,
          )
          const mode = value.applications.ghostty.mode
          if (mode === "default" || mode === "colors") {
            ghosttyMode = mode
          } else if (mode !== undefined) {
            invalid = true
            diagnostics.push({
              severity: "error",
              code: "invalid-theme",
              path: "theme.applications.ghostty.mode",
              message: "Expected default or colors",
            })
          }
        }
      }
    }
  }

  return Object.freeze({
    theme: Object.freeze({
      enabled,
      variant,
      shell: Object.freeze({ colors: shellColors, fluidGlass: shellFluidGlass }),
      applications: Object.freeze({
        ghostty: Object.freeze({ mode: ghosttyMode }),
      }),
    }),
    invalid,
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

const DASH_PANEL_ID_PATTERN = /^dash[1-9][0-9]*$/
const MAX_DASH_PANELS = 8

function readDashPanelDefinition(
  value: unknown,
  index: number,
  diagnostics: ConfigDiagnostic[],
): DashPanelDefinition | null {
  const path = `dashPanels.panels.${index}`
  if (!isObject(value)) {
    diagnostics.push({
      severity: "error",
      code: "invalid-field",
      path,
      message: "Expected a Dash Panel object; this entry was skipped",
    })
    return null
  }

  unknownFields(
    value,
    new Set([
      "id",
      "displayName",
      "enabled",
      "anchoring",
      "edge",
      "fluidGlassEnabled",
      "monitorTarget",
      "floatingGeometry",
    ]),
    path,
    diagnostics,
  )

  if (
    typeof value.id !== "string" ||
    !DASH_PANEL_ID_PATTERN.test(value.id)
  ) {
    diagnostics.push({
      severity: "error",
      code: "invalid-field",
      path: `${path}.id`,
      message:
        "Expected a stable panel id like dash1; this entry was skipped",
    })
    return null
  }

  let displayName = DEFAULT_DASH_PANEL_NAME
  if (value.displayName !== undefined) {
    if (
      typeof value.displayName === "string" &&
      value.displayName.trim().length > 0 &&
      value.displayName.trim().length <= MAX_DISPLAY_NAME_LENGTH
    ) {
      displayName = value.displayName.trim()
    } else {
      diagnostics.push({
        severity: "error",
        code: "invalid-field",
        path: `${path}.displayName`,
        message:
          `Expected a non-empty string no longer than ${MAX_DISPLAY_NAME_LENGTH} characters; the default was used`,
      })
    }
  }

  let enabled = true
  if (value.enabled !== undefined) {
    if (typeof value.enabled === "boolean") {
      enabled = value.enabled
    } else {
      diagnostics.push({
        severity: "error",
        code: "invalid-field",
        path: `${path}.enabled`,
        message: "Expected a boolean; the default was used",
      })
    }
  }

  let anchoring = true
  if (value.anchoring !== undefined) {
    if (typeof value.anchoring === "boolean") {
      anchoring = value.anchoring
    } else {
      diagnostics.push({
        severity: "error",
        code: "invalid-field",
        path: `${path}.anchoring`,
        message: "Expected a boolean; the default was used",
      })
    }
  }

  let fluidGlassEnabled = true
  if (value.fluidGlassEnabled !== undefined) {
    if (typeof value.fluidGlassEnabled === "boolean") {
      fluidGlassEnabled = value.fluidGlassEnabled
    } else {
      diagnostics.push({
        severity: "error",
        code: "invalid-panel-fluid-glass",
        path: `${path}.fluidGlassEnabled`,
        message: "Expected a boolean",
      })
    }
  }

  let edge: DashPanelEdge = "top"
  if (value.edge !== undefined) {
    if (
      value.edge === "top" ||
      value.edge === "bottom" ||
      value.edge === "left" ||
      value.edge === "right"
    ) {
      edge = value.edge
    } else {
      diagnostics.push({
        severity: "error",
        code: "invalid-panel-edge",
        path: `${path}.edge`,
        message: "Expected top, bottom, left, or right",
      })
    }
  }

  const monitorTarget = readDashPanelMonitorTarget(
    value.monitorTarget,
    `${path}.monitorTarget`,
    diagnostics,
  )
  const floatingGeometry = readDashPanelFloatingGeometry(
    value.floatingGeometry,
    `${path}.floatingGeometry`,
    diagnostics,
  )

  return Object.freeze({
    id: value.id as DashPanelId,
    displayName,
    enabled,
    anchoring,
    edge,
    fluidGlassEnabled,
    monitorTarget,
    floatingGeometry,
  })
}

function invalidFloatingGeometry(
  path: string,
  message: string,
  diagnostics: ConfigDiagnostic[],
): void {
  diagnostics.push({
    severity: "error",
    code: "invalid-floating-geometry",
    path,
    message,
  })
}

function readFloatingInteger(
  value: unknown,
  path: string,
  fallback: number,
  maximum: number,
  diagnostics: ConfigDiagnostic[],
): number {
  if (value === undefined) return fallback
  if (
    typeof value === "number" &&
    Number.isSafeInteger(value) &&
    value >= 0 &&
    value <= maximum
  ) {
    return value
  }
  invalidFloatingGeometry(
    path,
    `Expected an integer from 0 to ${maximum}`,
    diagnostics,
  )
  return fallback
}

function readDashPanelFloatingGeometry(
  value: unknown,
  path: string,
  diagnostics: ConfigDiagnostic[],
): DashPanelFloatingGeometry {
  if (value === undefined) return DEFAULT_DASH_PANEL_FLOATING_GEOMETRY
  if (!isObject(value)) {
    invalidFloatingGeometry(
      path,
      "Expected a floating geometry object",
      diagnostics,
    )
    return DEFAULT_DASH_PANEL_FLOATING_GEOMETRY
  }
  unknownFields(
    value,
    new Set(["margins", "roundness"]),
    path,
    diagnostics,
  )

  let margins = DEFAULT_DASH_PANEL_FLOATING_GEOMETRY.margins
  if (value.margins !== undefined) {
    if (!isObject(value.margins)) {
      invalidFloatingGeometry(
        `${path}.margins`,
        "Expected a four-side margin object",
        diagnostics,
      )
    } else {
      unknownFields(
        value.margins,
        new Set(["top", "right", "bottom", "left"]),
        `${path}.margins`,
        diagnostics,
      )
      margins = Object.freeze({
        top: readFloatingInteger(
          value.margins.top,
          `${path}.margins.top`,
          margins.top,
          MAX_DASH_PANEL_FLOATING_MARGIN,
          diagnostics,
        ),
        right: readFloatingInteger(
          value.margins.right,
          `${path}.margins.right`,
          margins.right,
          MAX_DASH_PANEL_FLOATING_MARGIN,
          diagnostics,
        ),
        bottom: readFloatingInteger(
          value.margins.bottom,
          `${path}.margins.bottom`,
          margins.bottom,
          MAX_DASH_PANEL_FLOATING_MARGIN,
          diagnostics,
        ),
        left: readFloatingInteger(
          value.margins.left,
          `${path}.margins.left`,
          margins.left,
          MAX_DASH_PANEL_FLOATING_MARGIN,
          diagnostics,
        ),
      })
    }
  }

  return Object.freeze({
    margins,
    roundness: readFloatingInteger(
      value.roundness,
      `${path}.roundness`,
      DEFAULT_DASH_PANEL_FLOATING_GEOMETRY.roundness,
      MAX_DASH_PANEL_ROUNDNESS,
      diagnostics,
    ),
  })
}

function invalidMonitorTarget(
  path: string,
  message: string,
  diagnostics: ConfigDiagnostic[],
): DashPanelMonitorTarget {
  diagnostics.push({
    severity: "error",
    code: "invalid-monitor-target",
    path,
    message,
  })
  return DEFAULT_DASH_PANEL_MONITOR_TARGET
}

function readDashPanelMonitorTarget(
  value: unknown,
  path: string,
  diagnostics: ConfigDiagnostic[],
): DashPanelMonitorTarget {
  if (value === undefined) return DEFAULT_DASH_PANEL_MONITOR_TARGET
  if (!isObject(value)) {
    return invalidMonitorTarget(
      path,
      "Expected an all-monitor or selected-connector target object",
      diagnostics,
    )
  }

  unknownFields(
    value,
    new Set(["mode", "connectors"]),
    path,
    diagnostics,
  )

  if (value.mode === "all") {
    if (value.connectors !== undefined) {
      diagnostics.push({
        severity: "warning",
        code: "ignored-field",
        path: `${path}.connectors`,
        message: "Connector names are ignored when monitor targeting uses all",
      })
    }
    return DEFAULT_DASH_PANEL_MONITOR_TARGET
  }

  if (value.mode !== "selected") {
    return invalidMonitorTarget(
      `${path}.mode`,
      "Expected all or selected",
      diagnostics,
    )
  }
  if (!Array.isArray(value.connectors) || value.connectors.length === 0) {
    return invalidMonitorTarget(
      `${path}.connectors`,
      "Selected monitor targeting requires at least one connector name",
      diagnostics,
    )
  }

  const connectors: string[] = []
  const seen = new Set<string>()
  for (let index = 0; index < value.connectors.length; index += 1) {
    const raw = value.connectors[index]
    if (typeof raw !== "string" || raw.trim().length === 0) {
      return invalidMonitorTarget(
        `${path}.connectors.${index}`,
        "Expected a non-empty monitor connector name",
        diagnostics,
      )
    }
    const connector = raw.trim()
    if (seen.has(connector)) {
      diagnostics.push({
        severity: "warning",
        code: "duplicate-monitor-connector",
        path: `${path}.connectors.${index}`,
        message: "Duplicate monitor connector name was ignored",
      })
      continue
    }
    seen.add(connector)
    connectors.push(connector)
  }
  connectors.sort()

  return Object.freeze({
    mode: "selected",
    connectors: Object.freeze(connectors),
  })
}

function readDashPanels(
  value: unknown,
  diagnostics: ConfigDiagnostic[],
): DashPanelCollection {
  if (value === undefined) return DEFAULT_DASH_PANEL_COLLECTION
  if (!isObject(value)) {
    diagnostics.push({
      severity: "error",
      code: "invalid-field",
      path: "dashPanels",
      message: "Expected an object; the default collection was used",
    })
    return DEFAULT_DASH_PANEL_COLLECTION
  }

  unknownFields(
    value,
    new Set(["nextOrdinal", "panels"]),
    "dashPanels",
    diagnostics,
  )

  let nextOrdinal = DEFAULT_DASH_PANEL_COLLECTION.nextOrdinal
  if (value.nextOrdinal !== undefined) {
    if (
      typeof value.nextOrdinal === "number" &&
      Number.isSafeInteger(value.nextOrdinal) &&
      value.nextOrdinal >= 2
    ) {
      nextOrdinal = value.nextOrdinal
    } else {
      diagnostics.push({
        severity: "error",
        code: "invalid-field",
        path: "dashPanels.nextOrdinal",
        message: "Expected a safe integer of at least 2; the default was used",
      })
    }
  }

  if (value.panels === undefined) {
    return Object.freeze({
      nextOrdinal,
      panels: DEFAULT_DASH_PANEL_COLLECTION.panels,
    })
  }
  if (
    !Array.isArray(value.panels) ||
    value.panels.length === 0 ||
    value.panels.length > MAX_DASH_PANELS
  ) {
    diagnostics.push({
      severity: "error",
      code: "invalid-panel-collection",
      path: "dashPanels.panels",
      message:
        `Expected 1 to ${MAX_DASH_PANELS} Dash Panels; the default collection was used`,
    })
    return DEFAULT_DASH_PANEL_COLLECTION
  }

  // One bad record costs itself, never the collection: every entry that
  // validates survives, duplicates keep their first occurrence, and the
  // primary panel is restored from defaults if the file lost it.
  const panels: DashPanelDefinition[] = []
  const seen = new Set<string>()
  for (let index = 0; index < value.panels.length; index += 1) {
    const panel = readDashPanelDefinition(
      value.panels[index],
      index,
      diagnostics,
    )
    if (!panel) continue
    if (seen.has(panel.id)) {
      diagnostics.push({
        severity: "error",
        code: "invalid-field",
        path: `dashPanels.panels.${index}.id`,
        message: `Duplicate panel id ${panel.id}; this entry was skipped`,
      })
      continue
    }
    seen.add(panel.id)
    panels.push(panel)
  }
  if (!seen.has(PRIMARY_DASH_PANEL_ID)) {
    diagnostics.push({
      severity: "error",
      code: "invalid-primary-panel",
      path: "dashPanels.panels",
      message:
        "The collection must contain the primary panel dash1; the default primary was restored",
    })
    panels.unshift(DEFAULT_DASH_PANEL_COLLECTION.panels[0])
  } else {
    // The primary leads the collection, whatever order the file used.
    panels.sort((left, right) =>
      left.id === PRIMARY_DASH_PANEL_ID
        ? -1
        : right.id === PRIMARY_DASH_PANEL_ID
          ? 1
          : 0,
    )
  }
  return Object.freeze({
    nextOrdinal,
    panels: Object.freeze(panels),
  })
}

export interface ValidationResult {
  readonly validity: ConfigValidity
  readonly effective: HyprShelldConfig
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
  if (version < LEGACY_CONFIG_VERSION) {
    return {
      validity: "invalid",
      effective: DEFAULT_CONFIG,
      diagnostics: [
        {
          severity: "error",
          code: "migration-required",
          path: "version",
          message: `Configuration version ${version} cannot be migrated`,
        },
      ],
      parsed: value,
    }
  }
  const migrating = version === LEGACY_CONFIG_VERSION
  if (migrating) {
    diagnostics.push({
      severity: "info",
      code: "configuration-migrated",
      path: "version",
      message:
        `Configuration version ${LEGACY_CONFIG_VERSION} was migrated in memory to version ${CURRENT_CONFIG_VERSION}`,
    })
  }

  unknownFields(
    value,
    migrating
      ? new Set(["version", "diagnostics", "fluidGlass"])
      : new Set([
          "version",
          "diagnostics",
          "colors",
          "theme",
          "fluidGlass",
          "dashPanels",
          "animations",
        ]),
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
        level = value.diagnostics.level as HyprShelldConfig["diagnostics"]["level"]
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

  let colorSource = DEFAULT_CONFIG.colors.source
  let invalidColors = false
  if (value.colors !== undefined && !migrating) {
    if (!isObject(value.colors)) {
      invalidColors = true
      diagnostics.push({
        severity: "error",
        code: "invalid-colors",
        path: "colors",
        message: "Expected a Colors configuration object",
      })
    } else {
      unknownFields(value.colors, new Set(["source"]), "colors", diagnostics)
      const source = value.colors.source
      if (!isObject(source)) {
        invalidColors = true
        diagnostics.push({
          severity: "error",
          code: "invalid-colors",
          path: "colors.source",
          message: "Expected a built-in palette source",
        })
      } else {
        unknownFields(source, new Set(["kind", "id"]), "colors.source", diagnostics)
        if (source.kind !== "builtin") {
          invalidColors = true
          diagnostics.push({
            severity: "error",
            code: "invalid-colors",
            path: "colors.source.kind",
            message: "Expected builtin",
          })
        } else if (source.id === "hyprglass") {
          colorSource = Object.freeze({
            kind: "builtin" as const,
            id: "coastline" as const,
          })
          diagnostics.push({
            severity: "info",
            code: "palette-renamed",
            path: "colors.source.id",
            message: "The former HyprGlassColors palette now resolves to Coastline",
          })
        } else if (!isBuiltinPaletteId(source.id)) {
          invalidColors = true
          diagnostics.push({
            severity: "error",
            code: "invalid-colors",
            path: "colors.source.id",
            message: "Expected coastline, nord, or dracula",
          })
        } else {
          colorSource = Object.freeze({ kind: "builtin" as const, id: source.id })
        }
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

  const themeResult = readTheme(
    migrating ? undefined : value.theme,
    lightMode ? "light" : "dark",
    diagnostics,
  )
  const theme = themeResult.theme

  let animationsEnabled = DEFAULT_CONFIG.animations.enabled
  let animationDurationMs = DEFAULT_CONFIG.animations.durationMs
  if (value.animations !== undefined && !migrating) {
    if (!isObject(value.animations)) {
      diagnostics.push({
        severity: "error",
        code: "invalid-field",
        path: "animations",
        message: "Expected an object; defaults were used",
      })
    } else {
      unknownFields(
        value.animations,
        new Set(["enabled", "durationMs"]),
        "animations",
        diagnostics,
      )
      if (typeof value.animations.enabled === "boolean") {
        animationsEnabled = value.animations.enabled
      } else if (value.animations.enabled !== undefined) {
        diagnostics.push({
          severity: "error",
          code: "invalid-field",
          path: "animations.enabled",
          message: "Expected a boolean; default was used",
        })
      }
      const duration = value.animations.durationMs
      if (
        typeof duration === "number" &&
        Number.isFinite(duration) &&
        duration >= MIN_ANIMATION_DURATION_MS &&
        duration <= MAX_ANIMATION_DURATION_MS
      ) {
        animationDurationMs = duration
      } else if (duration !== undefined) {
        diagnostics.push({
          severity: "error",
          code: "invalid-field",
          path: "animations.durationMs",
          message:
            `Expected a finite number from ${MIN_ANIMATION_DURATION_MS} to ` +
            `${MAX_ANIMATION_DURATION_MS}; default was used`,
        })
      }
    }
  }

  const required = (key: string): number =>
    numbers.get(key) ??
    (defaultMaterial[key as keyof typeof defaultMaterial] as number)

  const effective = freezeConfig({
    version: CURRENT_CONFIG_VERSION,
    diagnostics: { level },
    colors: { source: colorSource },
    theme,
    fluidGlass: {
      enabled,
      material: {
        glassLevel: required("glassLevel"),
        blurLevel: numbers.get("blurLevel") ?? null,
        tintLevel: numbers.get("tintLevel") ?? null,
        lightMode: theme.variant === "light",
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
    dashPanels: migrating
      ? DEFAULT_DASH_PANEL_COLLECTION
      : readDashPanels(value.dashPanels, diagnostics),
    animations: {
      enabled: animationsEnabled,
      durationMs: animationDurationMs,
    },
  })
  const recovered = diagnostics.some(({ severity }) => severity === "error")
  const invalidTargeting = diagnostics.some(
    ({ code }) => code === "invalid-monitor-target",
  )
  const invalidFloatingGeometry = diagnostics.some(
    ({ code }) => code === "invalid-floating-geometry",
  )
  const invalidPanelFluidGlass = diagnostics.some(
    ({ code }) => code === "invalid-panel-fluid-glass",
  )
  const invalidPanelEdge = diagnostics.some(
    ({ code }) => code === "invalid-panel-edge",
  )
  return {
    validity:
      invalidTargeting ||
      invalidFloatingGeometry ||
      invalidPanelFluidGlass ||
      invalidPanelEdge ||
      themeResult.invalid ||
      invalidColors
      ? "invalid"
      : recovered
        ? "recovered"
        : migrating
          ? "migrated"
          : "valid",
    effective,
    diagnostics: Object.freeze(diagnostics),
    parsed: value,
  }
}
