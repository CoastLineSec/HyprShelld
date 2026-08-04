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
  join(projectRoot, "src", "application", "HyprShelldApplication.ts"),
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

test("the control plane has no GTK or display dependency", () => {
  assert.doesNotMatch(applicationSource, /gi:\/\/(?:Gtk|Gdk)/)
  assert.doesNotMatch(applicationSource, /Gdk\.Display|get_default_display/)
  assert.match(applicationSource, /extends Gio\.Application/)
})

test("configuration owns the live primary Dash Panel definition", () => {
  assert.match(
    applicationSource,
    /panels: effective\.dashPanels\.panels/,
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
    /definition\.floatingGeometry/,
  )
  assert.match(
    surfaceManagerSource,
    /resolveBarGeometry\(/,
  )
})

test("monitor targeting observes authoritative connector availability", () => {
  assert.match(
    surfaceManagerSource,
    /resolveMonitorTarget\(\s*definition\.monitorTarget,/,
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
    /beginReveal\([\s\S]*setHidden\(false\)/,
  )
  assert.match(
    surfaceHostSource,
    /setDesiredTargets\(targets\)/,
  )
  // Exact target liveness is the primary glass gate. Aggregate output
  // liveness is retained only as the fail-closed older-plugin fallback.
  assert.match(
    surfaceHostSource,
    /setGlassLiveness\([\s\S]*status\.drawingTargets[\s\S]*status\.drawingOutputs[\s\S]*status\.targetLiveness/,
  )
  // A geometry change applies immediately: the compositor animates the
  // surface move and the plugin follows the live box, so the shell never
  // defers the geometry behind a plugin round trip.
  assert.match(
    surfaceManagerSource,
    /entry\.geometry = geometry\n\s*entry\.surface\?\.setGeometry\(geometry\)/,
  )
})

test("the compositor owns surface motion; the shell morphs only content", () => {
  // The layer surface is moved exclusively by compositor-animated margin
  // changes. The shell's own tick animation exists, but it may only travel
  // content inside the constant envelope — a per-frame touch of any layer
  // surface property would re-open the republish race class that killed
  // the old visibility animation.
  const morph = barSource.slice(
    barSource.indexOf("const beginMorph"),
    barSource.indexOf("const applyGeometry"),
  )
  assert.ok(morph.length > 0, "the content morph must exist")
  assert.match(morph, /add_tick_callback/)
  assert.doesNotMatch(morph, /Gtk4LayerShell\./)
  assert.doesNotMatch(morph, /set_default_size/)
  assert.match(morph, /applyVisualGeometry\(/)
  // Hidden panels and reduced motion drop straight into place.
  assert.match(barSource, /!hidden &&/)
  assert.match(barSource, /gtk_enable_animations !== false/)
  assert.match(barSource, /if \(next\) finishMorph\(\)/)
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
    /hidden \? 0 : exclusiveZone/,
  )
  assert.match(
    surfaceManagerSource,
    /entry\.visibilityState = "hidden"\s*\n\s*this\.releaseHiddenSurface\(entry\)\s*\n\s*void this\.emitTargets\(\)/,
  )
  assert.match(
    surfaceManagerSource,
    /releaseHiddenSurface\(entry: SurfaceEntry\): void \{[\s\S]*entry\.surface\?\.destroy\(\)[\s\S]*entry\.surface = null/,
  )
  assert.match(
    surfaceManagerSource,
    /const hidden = workspaceState === "fullscreen"/,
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
    /this\.cancelHiddenRetention\(entry\)\s*\n\s*entry\.visibilityRetention = "live"\s*\n\s*if \(entry\.surface\) \{/,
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
    /presentation:\s*\n?\s*entry\.surface === null \|\|\s*\n?\s*entry\.visibilityState !== "visible"/,
  )
})

test("hiding does not consult draw readiness", () => {
  // A hide is a compositor margin move. Whether glass is currently confirmed
  // on the output has no vote: the same surface slides out either way, and
  // gating on readiness is what once turned hides into hard pops.
  const hideBody = /private async beginHide\([\s\S]*?\n  \}/
    .exec(surfaceManagerSource)
  assert.ok(hideBody, "beginHide must exist")
  assert.doesNotMatch(hideBody[0], /glassReady/)
  assert.match(hideBody[0], /setHidden\(true\)/)
})

test("a stale grace timer cannot release a revived surface", () => {
  // The timer that ends the hidden grace period checks that the entry it
  // captured is still the live one, in the same revision, and still hidden.
  // Without that, a reveal followed by a new hide could have the first hide's
  // timer destroy the surface the reveal just reclaimed.
  assert.match(
    surfaceManagerSource,
    /entry\.hiddenRetentionSource = 0\s*\n\s*if \(\s*\n\s*this\.entries\.get\(entry\.identity\.instanceId\) === entry &&\s*\n\s*entry\.visibilityRevision === revision &&\s*\n\s*entry\.visibilityState === "hidden-grace"/,
  )
})

test("draw readiness has one winning writer", () => {
  // setTargetGlassReady defers through an idle guarded by a presentation
  // revision, and nothing else ever turns the glass class on. Every other
  // write is a fail-closed reset to neutral.
  assert.match(
    surfaceManagerSource,
    /if \(revision < this\.latestPresentationRevision\) return/,
  )
  assert.match(
    surfaceManagerSource,
    /current\.glassReady = ready\s*\n\s*current\.surface\?\.setGlassReady\(ready\)/,
  )
  assert.doesNotMatch(surfaceManagerSource, /setGlassReady\(true\)/)
})

test("the input region is the resting rectangle or nothing", () => {
  // The surface itself moves during compositor animation and input regions
  // are surface-local, so the region needs no translation — but a hidden
  // panel must never accept pointer input, including across a realize that
  // lands while it is hidden.
  assert.match(
    barSource,
    /const applyInputRegion = \(\): void => \{\s*\n\s*if \(hidden \|\| !currentMonitorRect\) \{/,
  )
  assert.match(
    barSource,
    /window\.connect\("realize", \(\) => \{\s*\n\s*applyInputRegion\(\)/,
  )
})

test("hide and reveal are compositor margin moves", () => {
  // The shell describes no motion. Hiding pushes the anchored-edge margin
  // negative by the full envelope and releases the exclusive zone; revealing
  // restores the margin. Hyprland animates the change like any other layer
  // re-arrangement, and the glass follows the live box.
  assert.match(
    barSource,
    /Gtk4LayerShell\.set_margin\(\s*\n?\s*layerWindow,\s*\n?\s*anchoredEdge,\s*\n?\s*hidden \? -envelopeExtent : 0,/,
  )
  assert.doesNotMatch(barSource, /visibilityFrame|startVisibility|prepareVisibility/)
  assert.doesNotMatch(
    surfaceManagerSource,
    /visibility_transitions|outwardTravel|startVisibility/,
  )
  const readinessSetter = barSource.slice(
    barSource.indexOf("setGlassReady(ready: boolean): void {"),
    barSource.indexOf("setGeometry(value: BarGeometry | null): void {"),
  )
  assert.doesNotMatch(
    readinessSetter,
    /applyGeometry/,
    "draw readiness must not reset the panel's placement",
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
  assert.doesNotMatch(barStyles, /hyprshelld-bar-attached/)
})

test("per-panel Fluid Glass policy owns target and morph eligibility", () => {
  assert.match(
    surfaceManagerSource,
    /entry\.geometry &&[\s\S]*this\.entryFluidGlassEligible\(entry\)[\s\S]*barGlassTarget/,
  )
  // Exact target liveness resolves through the shared policy before the
  // guarded writer runs. Disabling a panel's glass must still be able to land
  // neutral even when another target on its output is drawing.
  assert.match(
    surfaceManagerSource,
    /resolveReadyGlassTargets\([\s\S]*ready\.has\(entry\.identity\.targetId\)/,
  )
  assert.match(
    surfaceManagerSource,
    /\(!ready \|\| this\.entryFluidGlassEligible\(current\)\)/,
  )
  assert.match(
    applicationSource,
    /panels: effective\.dashPanels\.panels/,
  )
  assert.match(
    surfaceHostSource,
    /setPanelDefinitions\(\s*configuration\.panels,\s*configuration\.fluidGlass\.enabled/,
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
  assert.match(surfaceManagerSource, /recreateSurfacesFor\(/)
  assert.match(surfaceManagerSource, /entry\.recreation = "retiring"/)
  assert.match(surfaceManagerSource, /entry\.surface\?\.setGlassReady\(false\)/)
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

test("anchoring gates the reported attachment at every entry point", () => {
  // The gate lives in the one function every attachment change funnels
  // through, and entry creation applies the same policy before a surface
  // exists to funnel anything.
  assert.match(
    surfaceManagerSource,
    /const desired: BarAttachment = entry\.panel\.anchoring\s*\n\s*\? attachment\s*\n\s*: "floating"/,
  )
  assert.match(
    surfaceManagerSource,
    /const attachment: BarAttachment = definition\.anchoring\s*\n\s*\? attachmentStatus\?\.attachment \?\? "floating"\s*\n\s*: "floating"/,
  )
  // The workspace-transition path decides attachment too, and must ask the
  // same question.
  assert.match(
    surfaceManagerSource,
    /workspaceState === "maximized" && entry\.panel\.anchoring/,
  )
  // A live toggle re-applies the current reported attachment instead of
  // waiting for the next workspace event.
  assert.match(
    surfaceManagerSource,
    /anchoringChangedIds/,
  )
})

test("animation settings reach the surfaces on start and on apply", () => {
  // This wiring went missing once: the schema parsed, the wire carried it,
  // and nothing consumed it — every panel morphed forever regardless of
  // configuration. Both host entry points must hand it to the manager.
  const calls = surfaceHostSource.match(
    /this\.surfaces\.setAnimations\(configuration\.animations\)/g,
  )
  assert.equal(calls?.length, 2)
  assert.match(surfaceManagerSource, /setAnimations\(motion: BarMotionSettings\)/)
  assert.equal(
    surfaceManagerSource.match(/motion: this\.motion,/g)?.length,
    3,
    "every BarSurface construction site passes the live motion settings",
  )
})
