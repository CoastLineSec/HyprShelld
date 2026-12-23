# Shadows, glow and blur

[User guide](../index.md) · [Appearance](../appearance.md)

Open **Settings → Appearance**. [Check managed window settings](window-borders.md) first.

## Tune shadows

Turn on **Window shadows** in **Visual effects**, then use **Window shadow
rendering**. Shadows are on by default.

| Control | Effect and default |
| --- | --- |
| Include borders in window shadows | On. Size the shadow from the outside of the effective visible border instead of the main surface |
| Shadow range | 0–100, default 4. Expand the shadow beyond the window |
| Soft-shadow falloff | Integer 1–4, default 3. Higher values fade more quickly |
| Sharp shadow edges | Off. Draw a solid edge instead of soft falloff |
| Shadow scale | Exact decimal 0–1, default 1. Shrink the expanded shadow around its center. 0 is invisible |
| Horizontal shadow offset | −250–250, default 0. Positive moves right, negative moves left |
| Vertical shadow offset | −250–250, default 0. Positive moves down, negative moves up |

Hyprland expands by range, scales around the center, then applies the signed
offsets. Range, scale and both offsets affect sharp shadows too. Enabling sharp
edges disables only the soft-falloff control. Turning it off restores the
retained falloff. Turning shadows off disables the detailed controls without
erasing them.

Border inclusion is independent of shared border synchronization. It follows
the border each window actually draws, including Window Rules, and makes no
visible difference on a borderless window.

## Add an inner glow

**Inner window glow**, in **Visual effects**, is off by default. Its controls
appear under **Window inner glow**.

1. Set **Glow range** to at least 10.
2. Turn on **Inner window glow**.
3. Adjust **Glow falloff**, then choose **Save & apply**.

Range accepts 0–100 and defaults to 10. Falloff is an integer from 1 through 4,
default 3. Higher values fade more quickly. Glow colors are not edited by these
controls.

Values 0–9 can be saved only while glow is off. The range remains editable
while off, falloff is retained but disabled. This minimum protects against an
invalid rendered range at low output scales.

If an older saved configuration has glow enabled below 10, raise the range or
turn glow off, then save the repair. Settings shows the original values without
silently replacing them. **Retry apply** cannot use an unsafe saved revision
just because an unsaved draft repairs it. Recovery that would activate the
same unsafe combination is refused too. This protection cannot cover overrides
written in the loaded-last custom Lua file.

## Blur translucent backgrounds

Turn on **Blur backgrounds** in **Visual effects**, then open the **Blur rendering**
card. Blur is on by default. It is visible through eligible translucent
surfaces.

| Control | Effect and default |
| --- | --- |
| Blur size | 0–100, default 8. Configured blur radius |
| Blur passes | 0–10, default 1. Hyprland effectively uses 1–8 passes, preserving the saved number |
| Ignore window opacity | On. Prevent window opacity from reducing the blur contribution |
| Optimized blur rendering | On. Enable the optimized path required by global X-ray |
| X-ray floating windows | Off. Let eligible floating-window blur ignore tiled windows beneath it |

Turning blur off retains all its details. X-ray is unavailable unless blur and
optimized rendering are on. A Window Rule can override X-ray per window.
Layer Rules control layer-surface X-ray separately. Larger effective sizes and
pass counts can cost more GPU work.

Fine-tune the colors under **Blur color modulation**.

| Control | Range | Default |
| --- | --- | --- |
| Blur brightness | 0–2 | 1 |
| Blur contrast | 0–2 | 0.8916 |
| Blur noise | 0–1 | 0.0117 |
| Blur vibrancy | 0–1 | 0.1696 |
| Dark-area vibrancy | 0–1 | 0 |

Brightness below 1 dims the finished blurred color and noise. Above 1 it
brightens the input before the passes. Noise is a fixed spatial pattern, not
animated grain. Vibrancy increases saturation. Dark-area vibrancy has no
independent effect at vibrancy 0, but remains editable. All five choices retain
their values while blur is off and do not disable one another.

These values tune compositor blur. Use [Colors](../colors.md) for shell colors.

## Blur menus, input methods and special workspaces

Select which surfaces use blur under **Blur contexts**.

| Control | Default | Notes |
| --- | --- | --- |
| Blur special workspaces | Off | Blur behind an open special workspace, can add rendering cost |
| Blur pop-up menus | Off | Include eligible pop-ups such as context menus |
| Pop-up transparency cutoff | 0.20 | 0–1, skip pixels below the threshold |
| Blur input methods | Off | Include eligible input-method surfaces, such as candidate windows |
| Input-method transparency cutoff | 0.20 | 0–1, skip pixels below the threshold |

Each cutoff is disabled while its parent switch is off, but keeps its value.
Live mapped pop-ups use the saved cutoff directly. Their snapshot/fade-out
capture has a minimum 0.01 cutoff, which a layer owner's ignore-alpha Rule can
replace. Live input-method rendering uses the saved cutoff without that minimum.

If a special workspace keeps the previous blur or dimming level, close and reopen it. Extra blur can increase rendering cost.

[Adjust opacity and dimming](opacity.md) · [Save or recover changes](appearance-recovery.md)
