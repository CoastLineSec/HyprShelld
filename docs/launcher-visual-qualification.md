# Launchd visual qualification

This record covers the automated visual matrix for the native Launchd surface
and its **Settings → Launcher** page. It is development evidence, not a claim
that the compositor-facing surface has completed live-host acceptance.

## Automated matrix

Both suites passed at normal Qt scaling and again with
`QT_SCALE_FACTOR=1.25`:

| Surface | Result per run | Captured coverage |
| --- | --- | --- |
| Launchd panel | 44/44: 42 scene captures plus test-case initialization and cleanup | Dark and light themes; LTR and targeted RTL; reduced motion; wide 1120×760, portrait 760×1120, compact 600×700, and minimum edge-to-edge 360×420 layouts; browse, filtered, initializing, empty, empty-category, degraded, unavailable, querying, query-error, action-drawer, action-pending, action-error, activation-pending, and activation-error states |
| Launcher Settings | 14/14: 12 scene captures plus test-case initialization and cleanup | Dark and light themes; LTR and wide RTL; reduced motion; wide 1120×820, portrait 820×1120, and compact 620×760 layouts; ready, saved-missing-favorite, concurrent-change conflict, and catalog-offline states |

The panel suite also asserts responsive mode, theme foreground contrast,
category/grid placement in both layout directions, selection identity, status
visibility, action-drawer state, and reduced-motion operation. The Settings
suite asserts responsive mode, theme selection, preview availability, missing
favorite visibility, conflict presentation, offline presentation, and
reduced-motion operation. Captures are transient `/tmp` artifacts rather than
shipped project assets.

The source matrices are
[`tst_launcher_panel_visual_capture.qml`](../tests/visual/tst_launcher_panel_visual_capture.qml)
and
[`tst_launcher_settings_visual_capture.qml`](../tests/visual/tst_launcher_settings_visual_capture.qml).

## Output-routing evidence

The logical surface-router tests cover requested-output selection, focused- and
first-output fallback, one-surface retargeting and toggle behavior, refusal to
open without an output, idempotent dismissal, and output removal. Removing the
presented output closes the surface instead of silently moving it to another
display. See
[`tst_launcher_surface_router.qml`](../tests/qml/tst_launcher_surface_router.qml).

These are deterministic QML routing tests; they do not simulate a real
Hyprland output topology.

## Live acceptance still required

A separately authorized installation and live Hyprland run must still verify:

- layer-shell placement, anchoring, and exclusive/interactivity behavior;
- mixed-DPI and per-output scaling rather than one uniform Qt scale factor;
- landscape/portrait changes caused by real output rotation;
- keyboard focus, pointer focus, and launched-application focus on the active
  output, including the current empty activation-token path;
- click-through behavior outside the interactive surface; and
- output hotplug, removal, focus changes, and retargeting against live
  compositor events.

Until that run is authorized and recorded, the native Launchd slice has
automated responsive and state coverage but not live layer-shell or multi-output
acceptance.
