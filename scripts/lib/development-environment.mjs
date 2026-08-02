export const DEVELOPMENT_BASELINE = Object.freeze({
  ags: Object.freeze({
    major: 3,
    systemRoot: "/usr/share/ags/js",
  }),
  gjs: Object.freeze({
    minimumMajor: 1,
    minimumMinor: 79,
  }),
  gnim: Object.freeze({
    major: 1,
    minimumMinor: 9,
    minimumPatch: 1,
  }),
  node: Object.freeze({
    // The test runner uses --experimental-strip-types, which first shipped in
    // Node 22.6; an older Node passes environment verification and then cannot
    // run `npm test`.
    minimumMajor: 22,
    minimumMinor: 6,
  }),
})

export const GENERATED_DECLARATIONS = Object.freeze([
  "@girs/astal-4.0.d.ts",
  "@girs/gdk-4.0.d.ts",
  "@girs/gio-2.0.d.ts",
  "@girs/glib-2.0.d.ts",
  "@girs/adw-1.d.ts",
  "@girs/giounix-2.0.d.ts",
  "@girs/glibunix-2.0.d.ts",
  "@girs/gobject-2.0.d.ts",
  "@girs/gtk-4.0.d.ts",
  "@girs/system.d.ts",
  ".generated/types/ags/gtk4/index.d.ts",
  ".generated/types/ags/gtk4/jsx-runtime.d.ts",
  ".generated/types/gnim/index.d.ts",
  ".generated/types/gnim/gtk4/jsx-runtime.d.ts",
  ".generated/types/manifest.json",
])

export function parseVersion(value) {
  const match = String(value ?? "").match(/(\d+)\.(\d+)(?:\.(\d+))?/)
  if (!match) {
    return null
  }

  return {
    major: Number(match[1]),
    minor: Number(match[2]),
    patch: Number(match[3] ?? 0),
    text: `${match[1]}.${match[2]}.${match[3] ?? "0"}`,
  }
}

function versionAtLeast(actual, minimum) {
  const left = [actual.major, actual.minor, actual.patch]
  const right = [minimum.major, minimum.minor, minimum.patch]

  for (let index = 0; index < left.length; index += 1) {
    if (left[index] > right[index]) {
      return true
    }
    if (left[index] < right[index]) {
      return false
    }
  }
  return true
}

export function evaluateEnvironment(facts) {
  const checks = []

  function add(id, label, status, classification, detail) {
    checks.push({ id, label, status, classification, detail })
  }

  function requiredCommand(id, label) {
    const fact = facts.commands?.[id]
    if (!fact?.available) {
      add(id, label, "error", "missing-dependency", fact?.detail ?? "not found")
      return null
    }
    return fact
  }

  const node = requiredCommand("node", "Node.js")
  if (node) {
    const version = parseVersion(node.version)
    const baseline = DEVELOPMENT_BASELINE.node
    const supported = version &&
      (version.major > baseline.minimumMajor ||
        (version.major === baseline.minimumMajor &&
          version.minor >= baseline.minimumMinor))
    if (!supported) {
      add(
        "node-version",
        "Node.js version",
        "error",
        "unsupported-version",
        `${node.version ?? "unknown"}; requires >=${baseline.minimumMajor}.${baseline.minimumMinor}`,
      )
    } else {
      add("node-version", "Node.js version", "ok", "supported", node.version)
    }
  }

  const npm = requiredCommand("npm", "npm")
  if (npm) {
    const version = parseVersion(npm.version)
    if (!version) {
      add(
        "npm-version",
        "npm version",
        "error",
        "unsupported-version",
        npm.version ?? "unknown",
      )
    } else {
      add("npm-version", "npm version", "ok", "supported", npm.version)
    }
  }

  const ags = requiredCommand("ags", "AGS")
  if (ags) {
    const version = parseVersion(ags.version)
    if (!version || version.major !== DEVELOPMENT_BASELINE.ags.major) {
      add(
        "ags-version",
        "AGS version",
        "error",
        "unsupported-version",
        `${ags.version ?? "unknown"}; requires major ${DEVELOPMENT_BASELINE.ags.major}`,
      )
    } else {
      add("ags-version", "AGS version", "ok", "supported", ags.version)
    }
  }

  const gjs = requiredCommand("gjs", "GJS")
  if (gjs) {
    const version = parseVersion(gjs.version)
    const supported =
      version &&
      versionAtLeast(version, {
        major: DEVELOPMENT_BASELINE.gjs.minimumMajor,
        minor: DEVELOPMENT_BASELINE.gjs.minimumMinor,
        patch: 0,
      })
    if (!supported) {
      const minimum = `${DEVELOPMENT_BASELINE.gjs.minimumMajor}.${DEVELOPMENT_BASELINE.gjs.minimumMinor}`
      add(
        "gjs-version",
        "GJS version",
        "error",
        "unsupported-version",
        `${gjs.version ?? "unknown"}; requires >=${minimum}`,
      )
    } else {
      add("gjs-version", "GJS version", "ok", "supported", gjs.version)
    }
  }

  for (const [id, label] of [
    ["gtk4", "GTK 4"],
    ["gtk4LayerShell", "gtk4-layer-shell"],
  ]) {
    const fact = facts.native?.[id]
    if (!fact?.available) {
      add(id, label, "error", "missing-dependency", fact?.detail ?? "not found")
    } else {
      add(id, label, "ok", "available", fact.version)
    }
  }

  // Required rather than optional: the Settings application is built on
  // libadwaita, and hand-rolling its rows is what produced the accessibility
  // defects in the abandoned implementation.
  const adwaita = facts.native?.libadwaita
  add(
    "libadwaita",
    "libadwaita",
    adwaita?.available ? "ok" : "error",
    adwaita?.available ? "available" : "missing-dependency",
    adwaita?.available ? adwaita.version : adwaita?.detail ?? "not found",
  )

  for (const [id, label] of [
    ["ags", "AGS package metadata"],
    ["gnim", "Gnim package metadata"],
  ]) {
    const metadata = facts.metadata?.[id]
    const version = parseVersion(metadata?.version)
    if (!metadata?.available || !version) {
      add(
        `${id}-metadata`,
        label,
        "error",
        "missing-package-metadata",
        metadata?.detail ?? "package.json is missing or invalid",
      )
    } else if (
      (id === "ags" && version.major !== DEVELOPMENT_BASELINE.ags.major) ||
      (id === "gnim" &&
        (version.major !== DEVELOPMENT_BASELINE.gnim.major ||
          !versionAtLeast(version, {
            major: DEVELOPMENT_BASELINE.gnim.major,
            minor: DEVELOPMENT_BASELINE.gnim.minimumMinor,
            patch: DEVELOPMENT_BASELINE.gnim.minimumPatch,
          })))
    ) {
      add(
        `${id}-metadata`,
        label,
        "error",
        "unsupported-version",
        `${metadata.version} is outside the supported package range`,
      )
    } else {
      add(`${id}-metadata`, label, "ok", "available", `${metadata.version} at ${metadata.path}`)
    }
  }

  for (const [id, label] of [
    ["ags", "node_modules/ags link"],
    ["gnim", "node_modules/gnim link"],
  ]) {
    const link = facts.links?.[id]
    if (link?.status !== "ok") {
      add(
        `${id}-link`,
        label,
        "error",
        link?.status === "missing" ? "missing-generated-link" : "broken-generated-link",
        link?.detail ?? "link is missing or stale; run npm run bootstrap",
      )
    } else {
      add(`${id}-link`, label, "ok", "usable-generated-link", link.detail)
    }
  }

  for (const namespace of ["Astal-4.0", "GLibUnix-2.0", "GioUnix-2.0"]) {
    const fact = facts.girNamespaces?.[namespace]
    if (!fact?.available) {
      add(
        `gir-${namespace}`,
        `${namespace} GIR namespace`,
        "error",
        "missing-dependency",
        fact?.detail ?? "not discoverable",
      )
    } else {
      add(`gir-${namespace}`, `${namespace} GIR namespace`, "ok", "available", fact.detail)
    }
  }

  const npmPackages = facts.npmPackages ?? { missing: [], mismatched: [] }
  if (npmPackages.missing.length > 0 || npmPackages.mismatched.length > 0) {
    add(
      "npm-packages",
      "Project npm dependencies",
      "error",
      "missing-package-metadata",
      [...npmPackages.missing, ...npmPackages.mismatched].join("; "),
    )
  } else {
    add(
      "npm-packages",
      "Project npm dependencies",
      "ok",
      "available",
      "manifest versions installed",
    )
  }

  const missingGenerated = facts.generated?.missing ?? GENERATED_DECLARATIONS
  if (missingGenerated.length > 0) {
    add(
      "generated-declarations",
      "Generated declarations",
      "error",
      "missing-generated-declarations",
      `missing ${missingGenerated.join(", ")}; run npm run bootstrap`,
    )
  } else if ((facts.generated?.stale ?? []).length > 0) {
    add(
      "generated-declarations",
      "Generated declarations",
      "error",
      "stale-generated-declarations",
      `${facts.generated.stale.join("; ")}; run npm run bootstrap`,
    )
  } else {
    add("generated-declarations", "Generated declarations", "ok", "available", "complete")
  }

  return {
    ok: checks.every(({ status }) => status !== "error"),
    checks,
  }
}

export function formatEnvironmentReport(report) {
  const labels = {
    error: "ERROR",
    ok: "OK",
    warning: "WARN",
  }
  const lines = [
    report.ok
      ? "HyprGlassShell development environment is ready."
      : "HyprGlassShell development environment is not ready.",
  ]

  for (const check of report.checks) {
    lines.push(`[${labels[check.status]}] ${check.label}: ${check.detail}`)
  }

  return lines.join("\n")
}
