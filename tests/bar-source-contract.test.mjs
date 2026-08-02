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
const surfaceHostSource = readFileSync(
  join(projectRoot, "src", "surfaces", "SurfaceHost.ts"),
  "utf8",
)
const barStyles = readFileSync(
  join(projectRoot, "src", "styles", "bar.css"),
  "utf8",
)
const visibilitySource = readFileSync(
  join(projectRoot, "src", "bar", "visibility.ts"),
  "utf8",
)

test("bar uses GTK true-centering and bounded single-line labels", () => {
  assert.match(barSource, /<centerbox[\s\S]*shrinkCenterLast/)
  assert.match(barSource, /ellipsize=\{Pango\.EllipsizeMode\.END\}/)
  assert.match(
    barSource,
    /workspaceCharacterLimit\([\s\S]*primarySpan\(geometry\.monitorRect, edge\)/,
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

test("bar derives every accepted edge anchor without interaction handlers", () => {
  assert.match(barSource, /\? TOP \| LEFT \| RIGHT/)
  assert.match(barSource, /\? BOTTOM \| LEFT \| RIGHT/)
  assert.match(barSource, /\? LEFT \| TOP \| BOTTOM/)
  assert.match(barSource, /: RIGHT \| TOP \| BOTTOM/)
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

test("the surface host owns one shared clock and one shared event monitor", () => {
  assert.equal(
    [...surfaceHostSource.matchAll(/new ClockService\(/g)].length,
    1,
  )
  assert.equal(
    [...surfaceHostSource.matchAll(/new HyprlandEventMonitor\(/g)].length,
    1,
  )
  assert.match(surfaceHostSource, /this\.eventMonitor\.start/)
  assert.match(surfaceHostSource, /this\.eventMonitor\.stop/)

  // The supervisor must not reach past the host contract to build or drive a
  // surface service itself; that coupling is what the process split removes.
  assert.doesNotMatch(applicationSource, /new ClockService\(/)
  assert.doesNotMatch(applicationSource, /new HyprlandEventMonitor\(/)
  assert.doesNotMatch(applicationSource, /new FluidGlassService\(/)
  assert.doesNotMatch(applicationSource, /new SurfaceManager\(/)
})

test("configuration owns the live primary Dash Panel definition", () => {
  assert.match(
    applicationSource,
    /effective\.dashPanels\.panels\[0\]/,
  )
  assert.match(
    surfaceHostSource,
    /this\.surfaces\.setPanelDefinition/,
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
    /Gtk4LayerShell\.set_exclusive_zone\([\s\S]*barReservedExtent\(value\)/,
  )
  assert.match(
    barSource,
    /set_measure_overlay\(movingPlane, false\)[\s\S]*set_clip_overlay\(movingPlane, true\)/,
  )
  assert.match(
    barSource,
    /sizing\.heightRequest = nextEnvelopeExtent[\s\S]*sizing\.widthRequest = nextEnvelopeExtent/,
  )
  assert.match(
    barSource,
    /layerWindow\.set_default_size\(0, nextEnvelopeExtent\)[\s\S]*layerWindow\.set_default_size\(nextEnvelopeExtent, 0\)/,
  )
  assert.doesNotMatch(barSource, /layerWindow\.(?:width|height)Request/)
  assert.match(barSource, /layerWindow\?\.queue_resize\(\)/)
  assert.match(
    surfaceManagerSource,
    /beginReveal\([\s\S]*pendingVisibilityTransitions\.set/,
  )
  assert.match(
    surfaceHostSource,
    /setDesiredTargets\(targets, \{ visibilityTransitions \}\)/,
  )
  // The glass gate is the per-output liveness verdict, applied to every
  // entry at once; there is no per-target acknowledgement to wait for.
  assert.match(
    surfaceHostSource,
    /setOutputsDrawing\([\s\S]*status\.drawingOutputs/,
  )
  // A geometry change applies immediately: the compositor animates the
  // surface move and the plugin follows the live box, so the shell never
  // defers the geometry behind a plugin round trip.
  assert.match(
    surfaceManagerSource,
    /entry\.geometry = geometry\n\s*entry\.surface\?\.setGeometry\(geometry\)/,
  )
})

test("animated geometry uses a GTK frame clock and exact input region", () => {
  assert.match(barSource, /add_tick_callback/)
  assert.match(barSource, /frameClock\.get_frame_time\(\) \/ 1_000/)
  assert.match(barSource, /surface\.set_input_region\(region\)/)
  assert.match(barSource, /Gtk\.Settings\.get_default\(\)\?\.gtk_enable_animations/)
  assert.doesNotMatch(surfaceManagerSource, /session\.replace/)
})

test("fullscreen visibility uses a clipped overlay and no mapped hidden surface", () => {
  assert.match(barSource, /layer=\{Astal\.Layer\.OVERLAY\}/)
  assert.match(
    barSource,
    /Gtk4LayerShell\.set_layer\(window, Gtk4LayerShell\.Layer\.OVERLAY\)/,
  )
  assert.ok(
    barSource.indexOf("Gtk4LayerShell.set_layer") <
      barSource.indexOf("window.visible = true"),
    "the layer must be selected before the surface is mapped",
  )
  assert.match(barSource, /Object\.assign\(intrinsicElements, \{ fixed: Gtk\.Fixed \}\)/)
  assert.match(barSource, /widget\.overflow = Gtk\.Overflow\.HIDDEN/)
  assert.match(barSource, /envelope\.move\(/)
  assert.doesNotMatch(barSource, /transform:\s*translate/)
  assert.match(
    barSource,
    /Gtk4LayerShell\.set_exclusive_zone\(window, 0\)/,
  )
  assert.match(
    surfaceManagerSource,
    /entry\.visibilityState = "hidden-fullscreen"[\s\S]*const retirement = this\.emitTargets\(\)[\s\S]*retirement\.then\([\s\S]*this\.releaseHiddenSurface\(entry\)/,
  )
  assert.match(
    surfaceManagerSource,
    /releaseHiddenSurface\(entry: SurfaceEntry\): void \{[\s\S]*entry\.surface\?\.destroy\(\)[\s\S]*entry\.surface = null/,
  )
  assert.match(
    surfaceManagerSource,
    /workspaceState === "fullscreen"\s*\?\s*null\s*:\s*BarSurface/,
  )
})

test("a settled hidden surface is released after a bounded grace period", () => {
  // Destroying the surface the instant a panel hides forces the next reveal to
  // race the compositor into mapping a replacement, which the glass transition
  // then loses. Holding it briefly is what makes a rapid reveal reuse a mapped,
  // resolvable surface — but a panel that stays hidden must still release it.
  assert.match(
    visibilitySource,
    /export const DASH_PANEL_HIDDEN_RETENTION_MS = \d+/,
  )
  assert.match(
    surfaceManagerSource,
    /entry\.visibilityRetention = "grace"[\s\S]*GLib\.timeout_add\([\s\S]*DASH_PANEL_HIDDEN_RETENTION_MS,[\s\S]*this\.releaseHiddenSurface\(entry\)/,
  )
  // A reveal must claim the retained surface before the timer can fire behind
  // it, and every outright lifetime end must cancel the timer.
  assert.match(
    surfaceManagerSource,
    /this\.cancelHiddenRetention\(entry\)\s*\n\s*entry\.visibilityRetention = "live"\s*\n\s*const previousSurface = entry\.surface/,
  )
  assert.match(
    surfaceManagerSource,
    /cancelHiddenRetention\(entry: SurfaceEntry\): void \{[\s\S]*GLib\.source_remove\(entry\.hiddenRetentionSource\)/,
  )
  assert.doesNotMatch(
    surfaceManagerSource,
    /entry\.surface\?\.destroy\(\)\s*\n\s*entry\.surface = null\s*\n\s*entry\.visibilityInput = "absent"/,
    "surface release must go through releaseHiddenSurface so the grace timer cannot outlive it",
  )
  // A hidden panel is hidden whether or not the grace period still holds its
  // surface; reporting it as neutral would read as a visible unglassed panel.
  assert.match(
    surfaceManagerSource,
    /presentation:\s*\n?\s*entry\.surface === null \|\|\s*\n?\s*entry\.visibilityState === "hidden-fullscreen"/,
  )
})

test("hiding does not require draw readiness", () => {
  // Every republish briefly clears readiness for targets that carry no
  // handoff, so gating the hide animation on it let an unrelated monitor's
  // publish turn a hide into a hard pop — after prepareVisibility had already
  // released the exclusive zone.
  const hideGate = /private async beginHide\([\s\S]*?const canAnimate =([\s\S]*?)\n    if \(!canAnimate\)/
    .exec(surfaceManagerSource)
  assert.ok(hideGate, "beginHide must gate its animation explicitly")
  assert.doesNotMatch(hideGate[1], /entry\.glassReady/)
  assert.match(hideGate[1], /animationsEnabled\(\)/)
  assert.match(hideGate[1], /visibilityTransitionSupported/)
})

test("an interrupted visibility transition still reaches its endpoint", () => {
  // applyGeometry cancels the running tick callback. Without a completion
  // handoff the entry stays in hiding/revealing-* with an input state that no
  // longer describes the panel on screen, and nothing ever reconciles it.
  assert.match(
    barSource,
    /const finishVisibility = \(cancelled: boolean\): void => \{[\s\S]*pendingVisibilityComplete = null[\s\S]*if \(finish\) finish\(cancelled\)/,
  )
  assert.match(
    barSource,
    /const applyGeometry = \(value: BarGeometry \| null\): void => \{\s*\n[^\n]*\n\s*removeTickCallback\(\)\s*\n\s*finishVisibility\(true\)/,
  )
  assert.match(
    barSource,
    /destroy\(\): void \{[\s\S]*removeTickCallback\(\)\s*\n\s*finishVisibility\(true\)/,
  )
  assert.match(
    surfaceManagerSource,
    /startVisibility\(\s*\n?\s*accepted,\s*\n?\s*\(cancelled\) => \{/,
  )
  assert.match(
    surfaceManagerSource,
    /if \(cancelled\) \{\s*\n\s*entry\.visibilityFallbackReason =\s*\n?\s*"visibility-transition-cancelled"/,
  )
  // A request still waiting on the plugin has no tick callback to cancel, so
  // dropping the pending map alone would strand it.
  assert.match(
    surfaceManagerSource,
    /private cancelGlassPresentation\(\): void \{[\s\S]*const pending = \[\.\.\.this\.pendingVisibilityTransitions\.values\(\)\][\s\S]*this\.completeHide\(entry, request\.revision\)[\s\S]*this\.completeReveal\(entry, request\.destinationGeometry\)/,
  )
})

test("draw readiness has one winning writer", () => {
  // setTargetGlassReady defers through an idle guarded by a presentation
  // revision. The transition-acceptance path writes synchronously, so it has
  // to claim a newer revision or a stale idle lands on top of it and drops the
  // panel back to neutral mid-transition.
  assert.match(
    surfaceManagerSource,
    /applyGlassReadyNow\(entry: SurfaceEntry, ready: boolean\): void \{\s*\n\s*this\.latestPresentationRevision \+= 1/,
  )
  assert.match(
    surfaceManagerSource,
    /entry\.visibilityFallbackReason = null\s*\n(?:\s*\/\/[^\n]*\n)*\s*this\.applyGlassReadyNow\(entry, true\)/,
  )
  assert.doesNotMatch(
    surfaceManagerSource,
    /entry\.surface\.setGlassReady\(true\)\s*\n\s*entry\.glassReady = true/,
  )
})

test("the input region follows the panel, not its resting rectangle", () => {
  // Realize can land after prepareVisibility has translated the panel off the
  // output. Installing the untranslated rect there hands pointer input to a
  // panel nobody can see, while status still reports an empty input region.
  assert.match(
    barSource,
    /const applyVisibilityInputRegion = \(\): void => \{[\s\S]*visibilityOffset\.x/,
  )
  assert.match(
    barSource,
    /window\.connect\("realize", \(\) => \{\s*\n\s*applyVisibilityInputRegion\(\)/,
  )
  assert.match(
    barSource,
    /envelope\.move\(\s*\n?\s*content,\s*\n?\s*rect\.x \+ visibilityOffset\.x,[\s\S]*?applyVisibilityInputRegion\(\)/,
  )
})

test("fullscreen visibility is capability gated and uses authoritative draw timing", () => {
  assert.match(
    surfaceManagerSource,
    /visibilityTransitionSupported/,
  )
  assert.match(
    surfaceManagerSource,
    /acceptedVisibilityTransitions/,
  )
  assert.match(
    surfaceManagerSource,
    /entry\.surface\.startVisibility\(/,
  )
  assert.match(
    surfaceManagerSource,
    /entry\.visibilityRevision !== pending\.revision/,
  )
  assert.match(
    surfaceManagerSource,
    /surface\.animationsEnabled\(\)/,
  )
  const readinessSetter = barSource.slice(
    barSource.indexOf("setGlassReady(ready: boolean): void {"),
    barSource.indexOf("setGeometry(value: BarGeometry | null): void {"),
  )
  assert.doesNotMatch(
    readinessSetter,
    /applyGeometry/,
    "draw readiness must not reset a prepared visibility position",
  )
})

test("configuration reload reuses the authoritative geometry path", () => {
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
    /entry\.geometry &&[\s\S]*this\.entryFluidGlassEligible\(entry\)[\s\S]*barGlassTarget/,
  )
  assert.match(
    surfaceManagerSource,
    /this\.entryFluidGlassEligible\(current\)[\s\S]*current\.glassReady = ready/,
  )
  assert.match(
    applicationSource,
    /effective\.dashPanels\.panels\[0\]/,
  )
  assert.match(
    surfaceHostSource,
    /setPanelDefinition\(\s*configuration\.panel,\s*configuration\.fluidGlass\.enabled/,
  )
  assert.match(
    surfaceHostSource,
    /this\.fluidGlass\.setEnabled\(configuration\.fluidGlass\.enabled\)/,
  )
})

test("vertical panels preserve start center end with compact upright rows", () => {
  assert.match(
    barSource,
    /orientation=\{horizontal[\s\S]*Gtk\.Orientation\.HORIZONTAL[\s\S]*Gtk\.Orientation\.VERTICAL/,
  )
  assert.match(barSource, /createVerticalWorkspace\(/)
  assert.match(barSource, /createVerticalClock\(/)
  assert.match(barSource, /maxWidthChars: maximumCharacters/)
  assert.match(barSource, /justify: Gtk\.Justification\.CENTER/)
  assert.match(barSource, /label\.hexpand = true/)
  assert.match(barSource, /label\.halign = Gtk\.Align\.FILL/)
  assert.match(barSource, /widget\.hexpand = true/)
  assert.match(barSource, /widget\.halign = Gtk\.Align\.FILL/)
  assert.match(barSource, /xalign: 0\.5/)
  assert.match(
    barSource,
    /\$type="center"[\s\S]*hexpand=\{!horizontal\}[\s\S]*halign=\{Gtk\.Align\.FILL\}/,
  )
  assert.match(
    barSource,
    /\$type="end"[\s\S]*halign=\{horizontal \? Gtk\.Align\.END : Gtk\.Align\.FILL\}/,
  )
  assert.match(barSource, /Gtk\.AccessibleProperty\.LABEL/)
  assert.match(barSource, /widget\.tooltipText = text/)
  assert.doesNotMatch(barSource, /Gsk\.Transform/)
  assert.doesNotMatch(barSource, /\.rotate\(/)
  assert.doesNotMatch(barSource, /characters\.join\("\\n"\)/)
  assert.doesNotMatch(barSource, /set_property\("angle"/)
  assert.doesNotMatch(barSource, /set_base_gravity/)
  assert.match(barSource, /\$type="start"/)
  assert.match(barSource, /\$type="center"/)
  assert.match(barSource, /\$type="end"/)
})

test("edge changes recreate one logical runtime instance safely", () => {
  assert.match(surfaceManagerSource, /recreateSurfacesForEdge/)
  assert.match(surfaceManagerSource, /entry\.recreation = "retiring"/)
  assert.match(surfaceManagerSource, /entry\.surface\.setGlassReady\(false\)/)
  assert.match(surfaceManagerSource, /this\.releaseHiddenSurface\(entry\)/)
  assert.match(surfaceManagerSource, /entry\.recreation = "creating"/)
  assert.match(surfaceManagerSource, /entry\.lifetime = \+\+this\.nextLifetime/)
  assert.match(surfaceManagerSource, /entry\.recreation = "settled"/)
})

test("the compositor owns attachment motion, not the shell", () => {
  // Changing the panel's geometry moves its layer surface, and Hyprland
  // animates that move itself while the plugin reads the live animated box.
  // A shell-driven morph would be a second description of the same motion,
  // which is the disagreement this design exists to remove.
  assert.doesNotMatch(surfaceManagerSource, /coordinateSpace: "output-local"/)
  assert.doesNotMatch(
    surfaceManagerSource,
    /presentationOutputLocalMorphSupported/,
  )
  assert.doesNotMatch(surfaceManagerSource, /startMorph|prepareMorph/)
  // The handoff protocol is gone with it: the level-triggered per-output
  // liveness gate holds glass steady across a move, so nothing retains a
  // predecessor generation and nothing arms a handoff.
  assert.doesNotMatch(
    surfaceManagerSource,
    /[Hh]andoff/,
  )
})
