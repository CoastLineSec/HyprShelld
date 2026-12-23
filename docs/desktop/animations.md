# Animations and curves

[User guide](../index.md) · [Appearance](../appearance.md)

## Tune curves and animation rules

Open **Appearance → Animations**. Its master **Animations** switch is on by
default. Turning it off preserves all curves and rules. Their details remain
inspectable, but editing them requires turning animations back on. Whole-draft
Discard, Reset and Save remain available.

### Change an animation

1. Choose **Add animation rule**, or **Edit** beside an existing rule.
2. In **Animation leaf**, choose an unused event or animation family.
3. Set **Rule enabled**, **Speed**, **Curve**, and a **Leaf-specific style**.
4. Use the direction and amount controls when the selected style offers them.
5. Choose **Back to animations**, then **Save & apply**.

The new rule initially uses the first unused target, with enabled state on,
Speed 8, Curve `default` and Default style. Each of the 34 targets can appear
only once. **Move up**, **Move down** and **Remove** change the local
ordered draft. Disabling a rule preserves its speed, curve, style and position
but registers that animation as disabled. Removing a rule removes its explicit
override, allowing the animation tree's inheritance/defaults to apply.

**Speed** accepts a number greater than 0 through 100. Hyprland measures duration in deciseconds, so 3 gives 300 ms. Spring motion also depends on its spring parameters.

| Targets | Available styles |
| --- | --- |
| windows, windowsIn, windowsOut, windowsMove | Default style · Slide with optional direction · GNOME · GNOME, dynamic · Pop in with optional 0–100% amount |
| workspaces, workspacesIn, workspacesOut, specialWorkspace, specialWorkspaceIn, specialWorkspaceOut | Default style · Fade · Slide · Vertical slide · Slide and fade · Vertical slide and fade. Slide styles have optional direction and 0–100% amount |
| borderangle, shadowangle, glowangle | Default style · Loop · Once |
| layers, layersIn, layersOut | Default style · Fade · Slide with optional direction · Pop in with optional 0–100% amount |
| Other targets | Default style |

Available targets include `global`, `windows`, `layers`, `fade`, `border`,
`borderangle`, `shadowangle`, `glowangle`, `workspaces`, `zoomFactor`,
`monitorAdded`, `layersIn`, `layersOut`, `windowsIn`, `windowsOut`, `windowsMove`,
`fadeIn`, `fadeOut`, `fadeSwitch`, `fadeShadow`, `fadeGlow`, `fadeDim`,
`fadeLayers`, `fadeLayersIn`, `fadeLayersOut`, `fadePopups`, `fadePopupsIn`,
`fadePopupsOut`, `fadeDpms`, `workspacesIn`, `workspacesOut`, `specialWorkspace`,
`specialWorkspaceIn`, and `specialWorkspaceOut`.

### Tune an existing custom curve

Under **Custom curves**, choose **Edit** beside a saved curve. For a Bezier
curve, change **Point 1 x**, **Point 1 y**, **Point 2 x** and **Point 2 y**, each
from −1 through 2. For a Spring, edit **Stiffness**, **Dampening** and **Mass**.
Each must be greater than 0.5 and no greater than 1,000,000. Use **Back to
animations** and **Save & apply** when finished.

The editor can tune and reorder existing curves, but cannot add, remove,
rename, or change their type. An empty list still offers the built-in `default` and `linear` curves. If a saved
configuration already has a pending curve-structure change, its curves and
dependent animation rules stay together for the next sign-in. Staging does not
add structural editing to this page.

The `default` and `linear` names are always offered once. An existing custom
curve with either name is labeled **custom override**, and managed rules use
its authored type. Other custom curves appear by saved name.

[Save or recover changes](appearance-recovery.md)
