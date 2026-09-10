# Compositor visual editor integration

Contributor reference for the authored Appearance and Windows & Layout editors.
Normal use is documented in [Appearance](../../docs/appearance.md) and
[Windows & Layout](../../docs/windows-layout.md).

## Draft and activation boundaries

[CompositorOptionCatalog](../../src/qml/HyprShelld/Client/compositor_option_catalog.cpp)
qualifies the exact 40-value Appearance and 110-value Windows projections.
[CompositorSnapshotEditor](../../src/qml/HyprShelld/Client/compositor_snapshot_editor.cpp)
validates a complete candidate before whole-snapshot compare-and-swap.
Appearance's scalars, curves and animation rules share one aggregate edit;
Windows replaces only its scalar ownership set. Both retain foreign scalar and
complex-collection values. Default elision removes redundant direct overrides,
not custom user Lua.

The [client](../../src/qml/HyprShelld/Client/compositor_client.cpp) saves before
requesting Apply. Runtime can keep an exact reloadable current-session
projection separate from the full next-sign-in generation. An observed startup,
a verified reload and an unobserved staged target are distinct states.
The user-visible Retry targets the saved whole revision; it does not rebase a
draft. Recovery replaces whole-compositor desired state as a new revision.

Shared border and spacing values have separate Config1 owners and reconciliation
status. Appearance's synchronized controls are read-only, and its source buttons
are immediate source changes gated on a clean draft. Reset retains synchronized
geometry. Last-good recovery can be followed by reassertion of those current
shared values.

## Curves and animation records

The [Appearance editor](../../src/settings/AppearancePage.qml) preserves stable
record IDs, names and curve types while allowing parameter and order edits.
The snapshot editor rejects changes to the name-to-type map before persistence;
generic next-sign-in staging does not add structural curve controls.

Both native collections have a 256-record bound. Unique animation targets make
the authored maximum 34, because each target in the fixed tree can occur once.
Disabled records retain parameters and order and render with enabled=false.
Reset restores the synchronized saved curve collection exactly (including IDs,
order, names, types and parameters) and empties the authored animation list.

[Renderer](../../src/compositord/renderer.cpp) output restores the pinned Bezier
default, Spring default and Bezier linear definitions before authored curves.
Hyprland keeps separate typed maps across reloads. An authored same-name custom
curve selects that type for managed animation rules; it does not remove the
opposite-type built-in. The renderer emits hl.curve and hl.animation in stored
order with the matching bezier or spring key. Curve-structure changes and their
dependent animations remain together in the startup projection.

## Numerical and visual contracts

Exact blur-modulation, corner-power, shadow-scale and focus-threshold fields
do not quantize an existing value to a slider step. Signed shadow vectors
preserve both components. A local invalid string remains repairable but cannot
cross the validated save boundary. Opacity/dimming/cutoff sliders preserve an
off-grid value until interaction, then use their authored 0.05 step.

Appearance and layout previews are illustrations. Detailed corner, shadow,
glow, blur, contextual dimming, curve and rule values are accessible text
summaries rather than compositor-rendered evidence. Group-bar output also
depends on real group and rule state, fonts and monitor scale.

Relevant checks are
[Settings helpers](../../tests/compositor_settings_helpers_test.cpp),
[Settings QML](../../tests/qml/tst_settings_page.qml),
[renderer tests](../../tests/compositor_renderer_test.cpp) and
[service tests](../../tests/compositor_service_test.cpp). Their synthetic results
do not establish physical rendering or human interaction acceptance.
