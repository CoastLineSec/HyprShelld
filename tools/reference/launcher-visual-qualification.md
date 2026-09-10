# Searchd visual qualification

This record covers Searchd's synthetic Full launcher, Search bar, and Settings
visual matrices. It also records the bounded live Full launcher appearance
check completed before the Searchd service-identity migration. It does not
claim that the complete compositor-host matrix has passed.

## Reproducible automated matrix

The capture suites are registered as four serial CTest entries. Each suite runs
on an isolated D-Bus session with Qt's offscreen software renderer, once at
normal Qt scaling and once with `QT_SCALE_FACTOR=1.25`:

```text
searchd-surface-visual
searchd-surface-visual-scale-125
searchd-settings-visual
searchd-settings-visual-scale-125
```

The four registered tests pass. Each scale run covers 81 QML test cases:

| Surface | Result per scale | Captured coverage |
| --- | --- | --- |
| Full launcher and Search bar | 38/38: 36 captures plus test-case initialization and cleanup | Dark and light themes; LTR and targeted RTL; reduced-motion and motion-enabled states; wide, portrait, compact, and 360×420 edge-to-edge viewports; every Full launcher source including Folders; the fixed compact Applications, Files, Folders, Web order; disabled, empty, provider-failure, and activation-failure states |
| Searchd Settings | 43/43: 41 captures plus test-case initialization and cleanup | Dark and light themes; LTR and targeted RTL; reduced-motion and a motion-enabled indexing state; wide 1120×820/900, portrait 820×1120, and compact 620×760 viewports; Experience, Applications, Files & folders, and Web sections; conflicts, service loss, every filesystem lifecycle state, advanced extractor controls, maintenance, and delete confirmation |

The surface suite asserts that Full launcher queries remain scoped to the
visible Applications, Files, Folders, Settings, or Web source, while Search bar
results retain the fixed Applications, Files, Folders, Web section order and
never gain a Settings section. It also checks layout direction, shared border
geometry, theme selection, and both motion policies.

The Settings suite checks responsive layout, theme and direction, explicit
Full launcher and Search bar controls, shared-border status, conflict and
offline presentation, every index lifecycle state, aggregate and per-root
health, maintenance availability, the compact delete dialog, and the advanced
content and metadata cards. Its metadata capture reaches the exact media type
and field allowlists and the complete fixed extraction-limits card. The
motion-enabled Building capture verifies that the lifecycle pulse runs; all
reduced-motion captures verify that it remains stopped.

The 1.25× captures were inspected directly for representative dark, light,
wide, portrait, compact, RTL, motion-enabled, Full Folders, compact result,
Experience, metadata-limits, Building, and delete-confirmation states. The
primary content remains aligned and readable. Long Search bar results use the
surface's intended vertical scrolling, so later sections can sit below a short
viewport without being removed or reordered.

Captures are transient `/tmp` artifacts rather than shipped project assets.
The source matrices are
[`tst_searchd_surface_visual_capture.qml`](../../tests/visual/tst_searchd_surface_visual_capture.qml)
and
[`tst_launcher_settings_visual_capture.qml`](../../tests/visual/tst_launcher_settings_visual_capture.qml).

Run the complete registered matrix from a configured build with:

```bash
ctest --test-dir build -R '^searchd-(surface|settings)-visual(-scale-125)?$' --output-on-failure -j1
```

## What the synthetic matrix does not prove

The portrait captures swap the logical viewport dimensions; they do not rotate
a real Hyprland output. The 1.25× reruns apply one uniform Qt scale factor; they
do not emulate mixed per-output scale factors. Offscreen windows also do not
exercise layer-shell anchors, input regions, compositor focus, output hotplug,
or real application, file, folder, Settings, and browser activation.

## Output-routing evidence

The logical surface-router tests cover requested-output selection, focused- and
first-output fallback, one-surface retargeting and toggle behavior, refusal to
open without an output, independent explicit mode opens, idempotent dismissal,
and output removal. Removing the presented output closes the surface instead
of silently moving it to another display. See
[`tst_launcher_surface_router.qml`](../../tests/qml/tst_launcher_surface_router.qml).

These are deterministic QML routing tests; they do not simulate a real
Hyprland output topology.

## Recorded live check and remaining acceptance

On 2026-09-04, a manually started per-user development installation opened and
closed exactly one Full launcher surface on the focused output. Its application
grid, responsive presentation, and shared shell border were visually accepted.
The protected Hyprland entrypoint remained unmanaged and byte-identical. That
run used the same application implementation before its service identity moved
to Searchd.

On 2026-09-05, the unified Searchd development installation passed its initial
human live check. Both production modes rendered on the focused output and
Search1 reported a ready application catalog. Filesystem indexing remained off.
Super+Space was not attached in the unmanaged desktop session; that binding
limitation was accepted for development without changing the user's shortcuts.
This accepts the development checkpoint, not the complete live action or output
matrix. Extended file-search testing was deliberately deferred.

A separately authorized live Hyprland run must still verify:

- both Full launcher and Search bar layer-shell placement, anchoring, and
  exclusive/interactivity behavior;
- mixed-DPI and per-output scaling;
- landscape/portrait changes caused by real output rotation;
- keyboard and pointer focus plus the focus result of every real typed action
  on the active output;
- click-through behavior outside each interactive surface; and
- output hotplug, removal, focus changes, and retargeting against live
  compositor events.

Until those checks are recorded, Searchd has reproducible automated responsive
and state coverage plus initial development acceptance of the unified build,
but not complete live layer-shell, action, or multi-output acceptance.
