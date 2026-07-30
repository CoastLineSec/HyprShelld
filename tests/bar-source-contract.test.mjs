import assert from "node:assert/strict"
import { readFileSync } from "node:fs"
import { dirname, join } from "node:path"
import test from "node:test"
import { fileURLToPath } from "node:url"

const projectRoot = dirname(dirname(fileURLToPath(import.meta.url)))
const barSource = readFileSync(
  join(projectRoot, "src", "bar", "BarSurface.tsx"),
  "utf8",
)
const applicationSource = readFileSync(
  join(projectRoot, "src", "application", "HgsApplication.ts"),
  "utf8",
)
const surfaceManagerSource = readFileSync(
  join(projectRoot, "src", "surfaces", "SurfaceManager.ts"),
  "utf8",
)
const barStyles = readFileSync(
  join(projectRoot, "src", "styles", "bar.css"),
  "utf8",
)

test("bar uses GTK true-centering and bounded single-line labels", () => {
  assert.match(barSource, /<centerbox[\s\S]*shrinkCenterLast/)
  assert.match(barSource, /ellipsize=\{Pango\.EllipsizeMode\.END\}/)
  assert.match(
    barSource,
    /maxWidthChars=\{workspaceCharacterLimit\(geometry\?\.rect\.width \?\? 0\)\}/,
  )
  assert.match(barSource, /singleLineMode/)
})

test("right region is structurally present without fabricated content", () => {
  assert.match(
    barSource,
    /<box\s+\$type="end"[\s\S]*?\/>/,
  )
  const endRegion = barSource.match(/<box\s+\$type="end"[\s\S]*?\/>/)?.[0]
  assert.ok(endRegion)
  assert.doesNotMatch(endRegion, /<label|<image|<button/)
})

test("bar reserves top-edge space without keyboard or interaction handlers", () => {
  assert.match(barSource, /anchor=\{TOP \| LEFT \| RIGHT\}/)
  assert.match(barSource, /exclusivity=\{Astal\.Exclusivity\.EXCLUSIVE\}/)
  assert.match(barSource, /keymode=\{Astal\.Keymode\.NONE\}/)
  assert.doesNotMatch(barSource, /onClicked|onScroll|Gesture|EventControllerKey/)
})

test("destroyed bars reject late presentation, workspace, and clock updates", () => {
  assert.match(barSource, /if \(destroyed \|\| !content\) return/)
  assert.match(barSource, /if \(destroyed \|\| !workspaceLabel\) return/)
  assert.match(barSource, /if \(destroyed \|\| !clockLabel\) return/)
  assert.match(barSource, /destroyed = true/)
})

test("application owns one shared clock and one shared event monitor", () => {
  assert.equal(
    [...applicationSource.matchAll(/new ClockService\(/g)].length,
    1,
  )
  assert.equal(
    [...applicationSource.matchAll(/new HyprlandEventMonitor\(/g)].length,
    1,
  )
  assert.match(applicationSource, /this\.eventMonitor\.start/)
  assert.match(applicationSource, /this\.eventMonitor\.stop/)
})

test("configuration owns the live primary Dash Panel definition", () => {
  assert.match(
    applicationSource,
    /effective\.dashPanels\.panels\[0\]/,
  )
  assert.match(
    applicationSource,
    /this\.surfaces\?\.setPanelDefinition/,
  )
  assert.match(
    surfaceManagerSource,
    /new Map<string, SurfaceEntry>\(\)/,
  )
  assert.match(
    surfaceManagerSource,
    /this\.entries\.set\(identity\.instanceId, entry\)/,
  )
  assert.match(
    surfaceManagerSource,
    /this\.panelDefinition\.floatingGeometry/,
  )
  assert.match(
    surfaceManagerSource,
    /resolveBarGeometry\(/,
  )
})

test("monitor targeting observes authoritative connector availability", () => {
  assert.match(
    surfaceManagerSource,
    /resolveMonitorTarget\(\s*this\.panelDefinition\.monitorTarget,/,
  )
  assert.match(
    surfaceManagerSource,
    /monitor\.connect\("notify::connector"/,
  )
  assert.match(
    surfaceManagerSource,
    /connector !== null &&\s*connector !== entry\.connector/,
  )
})

test("authoritative monitor attachment updates the live bar geometry", () => {
  assert.match(
    surfaceManagerSource,
    /status\.attachments\.map\(\(attachment\)/,
  )
  assert.match(
    surfaceManagerSource,
    /this\.setMonitorAttachment\(\s*entry\.connector,/,
  )
  assert.match(barSource, /content\.queue_resize\(\)/)
  assert.match(barSource, /exclusivity=\{Astal\.Exclusivity\.EXCLUSIVE\}/)
  assert.match(
    barSource,
    /Gtk4LayerShell\.set_exclusive_zone\([\s\S]*barReservedHeight\(value\)/,
  )
  assert.match(
    surfaceManagerSource,
    /attachmentHandoffTargets\([\s\S]*entry\.glassReady && this\.entryFluidGlassEligible\(entry\),[\s\S]*geometry !== null/,
  )
  assert.match(
    surfaceManagerSource,
    /generationHandoffTargets\([\s\S]*transitionTargetIds,[\s\S]*glassReady/,
  )
  assert.match(
    applicationSource,
    /setDesiredTargets\(\s*targets,\s*\{ handoffTargetIds, morphs \}/,
  )
  assert.match(
    applicationSource,
    /this\.fluidGlass\.isTargetPresented\(target\.id\)/,
  )
  assert.match(
    surfaceManagerSource,
    /accepted\.has\(targetId\)[\s\S]*current\.surface\.startMorph\([\s\S]*current\.surface\.setGeometry\(transition\.geometry\)/,
  )
})

test("animated geometry uses a GTK frame clock and exact input region", () => {
  assert.match(barSource, /add_tick_callback/)
  assert.match(barSource, /frameClock\.get_frame_time\(\) \/ 1_000/)
  assert.match(barSource, /surface\.set_input_region\(region\)/)
  assert.match(barSource, /Gtk\.Settings\.get_default\(\)\?\.gtk_enable_animations/)
  assert.doesNotMatch(surfaceManagerSource, /session\.replace/)
})

test("configuration reload reuses the authoritative geometry and morph path", () => {
  assert.match(
    surfaceManagerSource,
    /floatingGeometriesEqual\(/,
  )
  assert.match(
    surfaceManagerSource,
    /this\.transitionEntryToGeometry\(\s*entry,\s*resolutions\.floating\.geometry/,
  )
  assert.match(
    surfaceManagerSource,
    /entry\.attachment !== "floating"/,
  )
  assert.match(
    surfaceManagerSource,
    /serializeGeometryResolution\(\s*entry\.identity,\s*entry\.floatingResolution/,
  )
})

test("neutral attached presentation is a square-cornered rectangle", () => {
  assert.match(
    barSource,
    /border-radius: \$\{radius\}px/,
  )
  assert.doesNotMatch(barStyles, /border-radius/)
  assert.doesNotMatch(barStyles, /hgs-bar-attached/)
})

test("per-panel Fluid Glass policy owns target and morph eligibility", () => {
  assert.match(
    surfaceManagerSource,
    /entry\.geometry && this\.entryFluidGlassEligible\(entry\)[\s\S]*barGlassTarget/,
  )
  assert.match(
    surfaceManagerSource,
    /entry\.glassReady && this\.entryFluidGlassEligible\(entry\)/,
  )
  assert.match(
    applicationSource,
    /setPanelDefinition\(\s*effective\.dashPanels\.panels\[0\],\s*effective\.fluidGlass\.enabled/,
  )
  assert.match(
    applicationSource,
    /this\.fluidGlass\.setEnabled\(effective\.fluidGlass\.enabled\)/,
  )
})
