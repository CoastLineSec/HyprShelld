import Adw from "gi://Adw?version=1"
import GLib from "gi://GLib?version=2.0"
import Gtk from "gi://Gtk?version=4.0"

import type { ConfigEdit } from "../../config/ConfigWriter.ts"
import type { ConfigPath } from "../../config/document.ts"
import {
  MAX_ANIMATION_DURATION_MS,
  MIN_ANIMATION_DURATION_MS,
} from "../../config/types.ts"
import { MAX_DISPLAY_NAME_LENGTH } from "../../config/validation.ts"
import {
  MAX_DASH_PANEL_FLOATING_MARGIN,
  MAX_DASH_PANEL_ROUNDNESS,
  PRIMARY_DASH_PANEL_ID,
} from "../../dash/types.ts"
import { readShellStatus } from "../shellStatus.ts"
import { configurationStore } from "../store.ts"
import {
  createDashPanelPreview,
  type DashPanelPreview,
} from "../DashPanelPreview.ts"
import { writingPage } from "./writingPage.ts"

const PANEL = ["dashPanels", "panels", "0"] as const
const EDGES = ["top", "bottom", "left", "right"] as const
const EDGE_LABELS = ["Top", "Bottom", "Left", "Right"]
const MARGIN_SIDES = ["top", "right", "bottom", "left"] as const
const MARGIN_LABELS: Readonly<Record<(typeof MARGIN_SIDES)[number], string>> = {
  top: "Top",
  right: "Right",
  bottom: "Bottom",
  left: "Left",
}

function panelPath(...rest: readonly string[]): readonly string[] {
  return [...PANEL, ...rest]
}

/**
 * A spin row that ignores the scroll wheel.
 *
 * Scrolling a page must never change a value in passing. The controller runs in
 * the capture phase so the wheel never reaches the spin button, and returns
 * false so the scrolled window still receives it and the page still scrolls.
 */
function spinRow(
  title: string,
  subtitle: string | null,
  upper: number,
): Adw.SpinRow {
  const row = new Adw.SpinRow({
    title,
    adjustment: new Gtk.Adjustment({
      lower: 0,
      upper,
      stepIncrement: 1,
      pageIncrement: 10,
    }),
    climbRate: 1,
    digits: 0,
  })
  if (subtitle) row.set_subtitle(subtitle)

  const scroll = new Gtk.EventControllerScroll({
    flags: Gtk.EventControllerScrollFlags.BOTH_AXES,
    propagationPhase: Gtk.PropagationPhase.CAPTURE,
  })
  scroll.connect("scroll", () => false)
  row.add_controller(scroll)
  return row
}

// Dash Panel — the bar HyprShelld draws on each monitor.
//
// Two shapes of write need care here. Selecting specific monitors is only valid
// alongside the list of them, so both cross in one write. And a configuration
// file that has never named a panel needs the panel's identity written with the
// first change, because a panel record without an id is discarded by validation
// rather than rejected — the reload would succeed and change nothing.
export function buildDashPanelPage(): Gtk.Widget {
  const store = configurationStore()
  const { widget, page, change, changeMany, start } = writingPage()
  const preview: DashPanelPreview = createDashPanelPreview()
  page.add(preview.widget)

  /** Every write carries the panel's identity when the file lacks it. */
  const withIdentity = (edits: readonly ConfigEdit[]): readonly ConfigEdit[] =>
    store.isStated(panelPath("id"))
      ? edits
      : [{ path: panelPath("id"), value: PRIMARY_DASH_PANEL_ID }, ...edits]

  const write = (path: readonly string[], value: unknown): void => {
    changeMany(withIdentity([{ path, value }]))
  }

  // ── Panel ───────────────────────────────────────────────────────────────
  const panelGroup = new Adw.PreferencesGroup({ title: "Panel" })
  const name = new Adw.EntryRow({ title: "Name" })
  const shown = new Adw.SwitchRow({
    title: "Show Panel",
    subtitle: "Turning this off removes the panel from every monitor",
  })
  const anchoring = new Adw.SwitchRow({
    title: "Anchor When Maximized",
    subtitle:
      "A maximized window pulls the panel flush to its screen edge; " +
      "off, the panel keeps floating",
  })
  panelGroup.add(name)
  panelGroup.add(shown)
  panelGroup.add(anchoring)
  page.add(panelGroup)

  // ── Placement ───────────────────────────────────────────────────────────
  const placement = new Adw.PreferencesGroup({ title: "Placement" })
  const edge = new Adw.ComboRow({
    title: "Edge",
    subtitle: "Which side of the screen the panel sits against",
    model: Gtk.StringList.new(EDGE_LABELS),
  })
  const monitors = new Adw.ComboRow({
    title: "Monitors",
    model: Gtk.StringList.new(["All Monitors", "Selected Monitors"]),
  })
  placement.add(edge)
  placement.add(monitors)
  page.add(placement)

  const selection = new Adw.PreferencesGroup({
    title: "Selected Monitors",
    description: "The panel appears only on the monitors chosen here",
  })
  selection.set_visible(false)
  page.add(selection)

  // ── Motion ──────────────────────────────────────────────────────────────
  // These two edit the shell-wide `animations` section, not this panel's
  // record: one cadence governs every Dash Panel, as one control should.
  const motionGroup = new Adw.PreferencesGroup({
    title: "Motion",
    description: "One control for every Dash Panel animation",
  })
  const animate = new Adw.SwitchRow({
    title: "Animate Motion",
    subtitle: "Panels glide into place; off, they drop straight in",
  })
  const speedScale = new Gtk.Scale({
    orientation: Gtk.Orientation.HORIZONTAL,
    adjustment: new Gtk.Adjustment({
      lower: MIN_ANIMATION_DURATION_MS,
      upper: MAX_ANIMATION_DURATION_MS,
      stepIncrement: 50,
      pageIncrement: 100,
    }),
    // The scale stores a duration, so faster is a smaller number; inverting
    // the widget keeps the natural reading — right means faster.
    inverted: true,
    drawValue: false,
    hexpand: true,
    valign: Gtk.Align.CENTER,
    widthRequest: 220,
  })
  speedScale.add_css_class("hyprshelld-speed-scale")
  const speed = new Adw.ActionRow({
    title: "Animation Speed",
    subtitle: "How quickly panels move",
  })
  speed.add_suffix(speedScale)
  speed.set_activatable_widget(speedScale)
  motionGroup.add(animate)
  motionGroup.add(speed)
  page.add(motionGroup)

  // ── Appearance ──────────────────────────────────────────────────────────
  const appearance = new Adw.PreferencesGroup({ title: "Appearance" })
  const glass = new Adw.SwitchRow({
    title: "Fluid Glass",
    subtitle: "Only applies while Fluid Glass is on for the whole shell",
  })
  const roundness = spinRow(
    "Corner Radius",
    "Rounding of the floating panel, in pixels",
    MAX_DASH_PANEL_ROUNDNESS,
  )
  appearance.add(glass)
  appearance.add(roundness)
  page.add(appearance)

  const marginGroup = new Adw.PreferencesGroup({
    title: "Margins",
    description:
      "Distance from each screen edge while floating. Sides are physical and do not rotate with the panel.",
  })
  const marginRows = new Map<string, Adw.SpinRow>()
  for (const side of MARGIN_SIDES) {
    const row = spinRow(MARGIN_LABELS[side], null, MAX_DASH_PANEL_FLOATING_MARGIN)
    marginRows.set(side, row)
    marginGroup.add(row)
  }
  page.add(marginGroup)

  // ── Monitor list ────────────────────────────────────────────────────────
  // Connected monitors come from the running shell; configured ones come from
  // the file. A configured monitor that is disconnected stays listed, because
  // dropping it silently would change the configuration by looking at it.
  let connected: string[] = []
  const connectorRows = new Map<string, Adw.SwitchRow>()

  const selectedConnectors = (): string[] => {
    const stated = store.effectiveValue([...PANEL, "monitorTarget", "connectors"])
    return Array.isArray(stated) ? stated.map(String) : []
  }

  const writeConnectors = (connectors: readonly string[]): void => {
    changeMany(
      withIdentity([
        { path: panelPath("monitorTarget", "mode"), value: "selected" },
        {
          path: panelPath("monitorTarget", "connectors"),
          value: [...connectors],
        },
      ]),
    )
  }

  const rebuildSelection = (): void => {
    for (const row of connectorRows.values()) selection.remove(row)
    connectorRows.clear()

    const chosen = new Set(selectedConnectors())
    const names = [...new Set([...connected, ...chosen])].sort()
    if (names.length === 0) {
      selection.set_description("No monitors are known while the shell is not running")
      return
    }

    for (const connector of names) {
      const row = new Adw.SwitchRow({ title: connector })
      if (!connected.includes(connector)) {
        row.set_subtitle("Not connected")
      }
      row.set_active(chosen.has(connector))
      row.connect("notify::active", () => {
        const next = new Set(selectedConnectors())
        if (row.get_active()) next.add(connector)
        else next.delete(connector)
        // Clearing the last monitor would make the document invalid and the
        // whole reload would be refused, so the switch is put back instead.
        if (next.size === 0) {
          row.set_active(true)
          return
        }
        writeConnectors([...next])
      })
      connectorRows.set(connector, row)
      selection.add(row)
    }
  }

  // Spin arrows fire a value change per click and held arrows fire
  // continuously; writing each one would run a write+reload per tick. One
  // trailing write per gesture is enough, and the file schema wants
  // integers, so values are rounded at the edge.
  const spinDebounces = new Map<string, number>()
  const writeSpinDebounced = (
    key: string,
    path: ConfigPath,
    value: () => number,
  ): void => {
    const pending = spinDebounces.get(key)
    if (pending !== undefined) GLib.source_remove(pending)
    spinDebounces.set(
      key,
      GLib.timeout_add(GLib.PRIORITY_DEFAULT, 250, () => {
        spinDebounces.delete(key)
        write(path, Math.round(value()))
        return GLib.SOURCE_REMOVE
      }),
    )
  }

  // A slider drag fires continuously; one trailing write per gesture.
  const writeAnimationSpeedDebounced = (): void => {
    const pending = spinDebounces.get("animation-speed")
    if (pending !== undefined) GLib.source_remove(pending)
    spinDebounces.set(
      "animation-speed",
      GLib.timeout_add(GLib.PRIORITY_DEFAULT, 250, () => {
        spinDebounces.delete("animation-speed")
        change(["animations", "durationMs"], Math.round(speedScale.get_value()))
        return GLib.SOURCE_REMOVE
      }),
    )
  }

  // ── Wiring ──────────────────────────────────────────────────────────────
  name.set_max_length(MAX_DISPLAY_NAME_LENGTH)
  name.connect("apply", () => {
    const value = name.get_text().trim()
    if (value.length === 0) return
    write(panelPath("displayName"), value)
  })
  shown.connect("notify::active", () => {
    write(panelPath("enabled"), shown.get_active())
  })
  anchoring.connect("notify::active", () => {
    write(panelPath("anchoring"), anchoring.get_active())
  })
  animate.connect("notify::active", () => {
    change(["animations", "enabled"], animate.get_active())
  })
  speedScale.connect("value-changed", () => {
    writeAnimationSpeedDebounced()
  })
  edge.connect("notify::selected", () => {
    const value = EDGES[edge.get_selected()]
    if (value === undefined) return
    write(panelPath("edge"), value)
  })
  glass.connect("notify::active", () => {
    write(panelPath("fluidGlassEnabled"), glass.get_active())
  })
  roundness.connect("notify::value", () => {
    writeSpinDebounced(
      "roundness",
      panelPath("floatingGeometry", "roundness"),
      () => roundness.get_value(),
    )
  })
  for (const side of MARGIN_SIDES) {
    const row = marginRows.get(side)
    row?.connect("notify::value", () => {
      writeSpinDebounced(
        `margin-${side}`,
        panelPath("floatingGeometry", "margins", side),
        () => row.get_value(),
      )
    })
  }
  let revertingMonitors = false
  monitors.connect("notify::selected", () => {
    if (revertingMonitors) return
    if (monitors.get_selected() === 0) {
      // Leaving the connector list behind would be reported as an ignored
      // field on every load, so it goes with the mode that used it.
      changeMany(
        withIdentity([
          { path: panelPath("monitorTarget", "mode"), value: "all" },
          { path: panelPath("monitorTarget", "connectors") },
        ]),
      )
      selection.set_visible(false)
      return
    }
    // Selecting specific monitors with none chosen is invalid, so the currently
    // connected set seeds the choice.
    const chosen = selectedConnectors()
    const seed = chosen.length > 0 ? chosen : connected
    if (seed.length === 0) {
      // Rolling the combo back must not re-enter this handler: the nested
      // run took the selected===0 branch and deleted the connector list.
      revertingMonitors = true
      monitors.set_selected(0)
      revertingMonitors = false
      return
    }
    writeConnectors(seed)
    selection.set_visible(true)
  })

  const show = (): void => {
    name.set_text(String(store.effectiveValue(panelPath("displayName")) ?? ""))
    shown.set_active(store.effectiveValue(panelPath("enabled")) !== false)
    glass.set_active(
      store.effectiveValue(panelPath("fluidGlassEnabled")) !== false,
    )
    anchoring.set_active(
      store.effectiveValue(panelPath("anchoring")) !== false,
    )
    animate.set_active(
      store.effectiveValue(["animations", "enabled"]) !== false,
    )
    speedScale.set_value(
      Number(store.effectiveValue(["animations", "durationMs"]) ?? 400),
    )

    const currentEdge = store.effectiveValue(panelPath("edge"))
    const edgeIndex = EDGES.indexOf(currentEdge as (typeof EDGES)[number])
    edge.set_selected(edgeIndex < 0 ? 0 : edgeIndex)

    roundness.set_value(
      Number(store.effectiveValue(panelPath("floatingGeometry", "roundness")) ?? 0),
    )
    for (const side of MARGIN_SIDES) {
      marginRows
        .get(side)
        ?.set_value(
          Number(
            store.effectiveValue(
              panelPath("floatingGeometry", "margins", side),
            ) ?? 0,
          ),
        )
    }

    const mode = store.effectiveValue([...PANEL, "monitorTarget", "mode"])
    monitors.set_selected(mode === "selected" ? 1 : 0)
    selection.set_visible(mode === "selected")
    rebuildSelection()
    updatePreview()
  }

  const updatePreview = (): void => {
    const currentEdge = EDGES[edge.get_selected()] ?? "top"
    preview.update({
      edge: currentEdge,
      enabled: shown.get_active(),
      glassEnabled: glass.get_active(),
      roundness: Math.round(roundness.get_value()),
      margins: {
        top: Math.round(marginRows.get("top")?.get_value() ?? 0),
        right: Math.round(marginRows.get("right")?.get_value() ?? 0),
        bottom: Math.round(marginRows.get("bottom")?.get_value() ?? 0),
        left: Math.round(marginRows.get("left")?.get_value() ?? 0),
      },
    })
  }

  for (const control of [shown, glass, edge, roundness, ...marginRows.values()]) {
    control.connect("notify", updatePreview)
  }

  start(show)

  void readShellStatus()
    .then((status) => {
      if (status.kind !== "running") return
      connected = [
        ...new Set(
          status.status.bars.outputs
            .map((output) => output.connector)
            .filter((connector) => connector.length > 0),
        ),
      ]
      rebuildSelection()
    })
    .catch(() => undefined)

  return widget
}
