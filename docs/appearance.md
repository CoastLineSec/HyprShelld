# Appearance

[User guide](index.md) · [Settings basics](settings.md)

Open **Settings → Appearance** to personalize the shell or change managed
window effects. These are separate settings: changing light/dark mode or shell
colors does not require taking over your Hyprland configuration.

## Choose what to personalize

| I want to… | Open |
| --- | --- |
| Change controls and the layout of Settings | [Control style](#choose-a-control-style) |
| Coordinate the share picker and authentication prompts | [Hyprland dialogs](#hyprland-dialogs) |
| Use light or dark mode, or switch automatically | [Appearance schedules](appearance-automation.md) |
| Choose an accent, extract wallpaper colors, or use the picker | [Appearance → Colors](colors.md) |
| Warm the display at night | [Night Light](appearance-automation.md#configure-night-light) |
| Change shell border geometry or spacing | [Bar](bar.md) |
| Select pictures, a day/night pair, or a rotating folder | [Wallpaper](wallpaper.md) |
| Change window blur, opacity, shadows, glow, or animation rules | The managed window controls below |

Light/dark mode selects which palette to use. Colors supplies that palette.
Wallpaper can follow the same mode or rotate independently. Night Light changes
display warmth, not the saved palette or wallpaper image.

## Choose a control style

Open **Settings → Appearance → Control style** and select a preview.
Each preview shows a switch in both positions. You can also focus a preview
and use the arrow keys to choose another style.

| Style | Controls across HyprShelld | Inside Settings |
| --- | --- | --- |
| **Simple** (default) | Soft corners and filled switches | A soft sidebar highlight, relaxed groups and filled tabs |
| **Fluid** | Rounded buttons, subtle highlights and wider switch handles | An inset sidebar, an accent pill for the current page, tinted cards and rounded tabs |
| **Structured** | Defined fields and slim switches with On and Off labels where space allows | A line beside the current page, distinct control rows and underlined tabs |
| **Precise** | Fine outlines, compact switches and distinct hover borders | Tighter spacing, smaller headings and outlines around the current page, groups and tabs |

The saved choice updates controls in the running shell, Settings, Calendar,
Email, Contactsd and [Files](files.md). Settings also uses the style for its
layout, sliders, search fields,
dropdown lists, scrollbars and dialogs. Open **Input** to compare the sidebar,
tabs and keyboard controls together.

In [Calendard](calendard.md), try switching between **Month** and **Week**.
The same style carries through the view tabs, selected date, event rows,
timeline and editor. Calendar colors still identify each event's source.

In [Emaild](emaild.md), the account list, selected account, status panel and
**Preferences** dialog use the same style. Changing styles keeps your account
selection and any unsaved layout choices.

On the bar, open **Volume** or the calendar to compare the styles. Simple
uses a soft highlight. Fluid adds tinted capsules and rounder panel corners.
Structured marks the selected widget with a short line and adds an accent
beside panel titles. Precise uses compact headings and fine outlines.

Changing styles keeps the open panel and your widget positions in place.
With a standalone bar, the panel opens a small gap and closes it again
before retracting. With a connected frame, the panel stays joined to the
frame, including both edges at a corner.

Simple uses gentle fades and a round slider handle. Fluid adds a wider handle,
tinted menus and a slight spring as dialogs open. Structured uses a ring on
sliders, accent lines and quicker transitions. Precise adds scale marks where
space allows and responds immediately. Dragging a slider always follows the
pointer. Closing a dialog takes effect immediately in every style.

Turn off **Animations** in **Appearance** and save the change to skip these
control transitions. Settings, Calendard and bar popouts also skip them when Qt reports
a preference for reduced motion. In a search field, use the clear button or press **Esc**
to empty a query without leaving the field.

Try **Settings → Time → Hour format** to see how the same choice can appear
as two adjoining buttons, a menu or radio buttons. Narrow controls use a menu
when both labels would not fit.

**Reset** restores Simple. Your colors, light or dark mode, fonts and desktop
layout stay the same. Other applications and the separate native lock and
login screens keep their own controls. Fluid works without a compositor plugin.

If saving fails, the previous style stays selected. If the settings service
disconnects, open windows keep their last confirmed style until it reconnects.

### Navigate Settings with the keyboard

Use **Tab** and **Shift+Tab** to move between controls. Long pages scroll
to bring the focused control into view. In **Control style**, **Color mode**
and the appearance schedule, Tab enters the group at the selected option.
Use the arrow keys to choose an available option. The outline follows keyboard
focus. The check mark identifies the saved choice while a change is pending.

Use **Up** or **Down** on a numeric stepper to adjust its value. In an
editable stepper, type a value and press **Enter** to confirm it. Changing
the control style keeps the current edit in place.

When Qt reports a high-contrast preference, Settings and the bar strengthen
control outlines and use solid surfaces in place of reflective highlights. The
selected style and saved color palette stay in place.

## Hyprland dialogs

On Hyprland, the share picker and [authentication prompts](settings.md#check-graphical-authentication)
automatically follow **Settings → Appearance**. Choose a control style,
[colors](colors.md), a font family or an icon theme there. Scheduled mode
changes and new wallpaper palettes reach [Hyprtoolkit](https://wiki.hypr.land/hypr-ecosystem/user/hyprtoolkit/)
apps even when Settings is closed. Unsaved color previews stay in Settings.

The style sets the corners of fields and buttons. The Polkit window itself
uses the [normal window corners](#match-window-borders-and-spacing-to-the-shell),
including any window border override. Personal Hyprland rules still apply.
Hyprtoolkit uses a single text color on several surfaces, so a dialog may
adjust a shade for readability. GTK file choosers, the region outline and
other authentication agents use their own controls.

To check a change, open [Test sharing](settings.md#check-screen-sharing-and-capture)
and cancel the picker. On first login the shell allows up to one second for
the theme file to appear before checking for an authentication agent. If the
file arrives later, a running app may need to reopen or wait until the next
login. HyprShelld leaves existing agents running.

### Keep or restore personal dialog settings

HyprShelld creates `$XDG_CONFIG_HOME/hypr/hyprtoolkit.conf` (normally
`~/.config/hypr/hyprtoolkit.conf`) when missing. It updates only its marked
section. If you already have a personal file, HyprShelld leaves it alone.

- To use the shell theme with an existing file, open **Settings → Appearance →
  Personal Hyprtoolkit settings**. Choose **Review changes**, then **Use shell
  appearance**. Your original lines stay in the file. Review again if the file
  or saved theme changes.
- **Restore personal settings** removes the managed section and keeps your
  other lines. Your personal file stays independent through future changes.
- If you edit the marked section by hand, updates stop to protect your work.
  Back up the file, restore the intact section or remove it including both
  markers, then choose **Refresh**. Leave the file in place to keep personal
  control. Deleting the file allows automatic creation again.
- **Apply again** retries a pending update. HyprShelld skips linked files,
  linked `hypr` directories and files over 256 KiB.

## Shared fonts and icons

In **Typography & icons**, choose a system-installed font family and icon theme,
then select **Save typography and icons**. These choices update HyprShelld
and managed Hyprtoolkit dialogs. They also apply to the next lock screen
and the personal login appearance draft. **Use desktop defaults**
changes the draft; save it to apply. **Discard** restores the saved choices.

If a selected font or icon theme is no longer installed, the desktop default
is used without deleting your preference. If another Settings window changes
the same preferences, **Load saved** lets you explicitly discard your draft.
See [Lock & Login](lock-login.md) for the distinction between a saved appearance
and an installed login screen.

### Accessibility links

Below **Typography & icons**, use **Accessibility** to open **Colors**,
**Display scale**, **Animations** or **Keyboard shortcuts**. Scaling changes
both text and controls on the selected display. **Animations** opens the
Hyprland motion settings. Selecting a link leaves your preferences unchanged.

## Before changing window effects

The **Visuals** and **Animations** tabs share one managed Hyprland draft.
Discard, Reset, Save, conflict handling, and recovery apply to that whole draft,
not to the separate shell color and scheduling preferences.

Managed controls require HyprShelld to manage the Hyprland entrypoint and have
a usable current configuration. If they are unavailable, read
[Before managing Hyprland](getting-started.md#before-managing-hyprland) before
deciding whether to take control in **Displays**. Appearance never starts that
process implicitly. The values shown are managed choices, not a reading of
every live value; your loaded-last `user-custom.lua` can override them.

## Visual choices

Use **Visuals** for window geometry and effects; use **Animations** for motion.
Make a small change, choose **Save & apply**, then check a real window. The
illustration explains relationships, but is not a test of compositor rendering.

The controls below use logical layout pixels rather than physical display
pixels. Disabled dependent controls keep their saved values.

### Match window borders and spacing to the shell

HyprShelld normally synchronizes window border thickness and corner radius
with **Bar → Shared shell border**, and window gaps with Bar's shared spacing.
These controls show **Controlled by HyprShelld** while synchronized.

1. Change the shared values on [Bar](bar.md) to keep the shell and windows
   aligned.
2. To make only window borders different, return to **Appearance → Visuals →
   Window style** and choose **Override window borders**.
3. To make only window gaps different, choose **Override window spacing** in
   **Window spacing**.
4. Edit the now-unlocked values and choose **Save & apply**.

Finish or discard any Appearance draft before changing a synchronization
source. Source buttons are separate saved actions, not changes waiting for
**Save & apply**. Each **Sync with HyprShelld** button restores only its own
group; changing the border source does not change the spacing source.

| Control | Range and default without synchronization |
| --- | --- |
| Border thickness | 0–20; default 1 |
| Corner radius | 0–20; default 0 |
| Inner window gaps | Separate Top, Right, Bottom and Left integers; default 5 on each side |
| Outer window gaps | Separate Top, Right, Bottom and Left integers; default 20 on each side |

New shared shell preferences instead use an enabled 1-pixel border, radius 15,
inner spacing 8 and outer spacing 12. Synchronized inner gaps use the shared
value on all four sides; outer gaps use it on the right, bottom and left, with
top 0 because the Bar reservation already supplies that space. Hiding the
shared border line makes the window border width 0 without forgetting the
saved width or radius.

The Bar can still attach to a covering maximized window when normal gaps are
overridden. The managed maximize rule must be active before relying on that
window being gapless. True fullscreen and maximized windows are different
states; see [Bar placement](bar.md).

Synchronization applies reloadable values from a usable managed session
baseline and keeps unrelated next-sign-in changes staged. Without that baseline,
values may remain saved rather than active. The Bar can keep using its saved
style even when compositor management is unavailable; it does not take over
Hyprland. Read the group status and use **Retry synchronization** when offered.
A failed update keeps the last verified window appearance rather than endlessly
reloading it in the background.

### Shape window corners

**Window corner power** accepts an exact decimal from 2 through 10, default 2.
At 2 the corner is circular; higher values make it squarer. Hyprland also
multiplies the radius by half the power, so increasing it changes the effective
geometry, not just the curve style.

Power is independent of synchronized borders and stays editable at radius 0.
A [Window Rule](rules.md) can supply a nonzero radius while inheriting the global
power. Fractional power is rendered more precisely than Hyprland's integer
corner hit testing, so the pointer/resize boundary can be a coarser
approximation of the visible curve.

A window already closing can finish its fade from a snapshot captured before
the change. Judge a new corner setting on a window that is still open.

### Tune shadows

Turn on **Window shadows** in **Visual effects**, then use **Window shadow
rendering**. Shadows are on by default.

| Control | Effect and default |
| --- | --- |
| Include borders in window shadows | On. Size the shadow from the outside of the effective visible border instead of the main surface |
| Shadow range | 0–100; default 4. Expand the shadow beyond the window |
| Soft-shadow falloff | Integer 1–4; default 3. Higher values fade more quickly |
| Sharp shadow edges | Off. Draw a solid edge instead of soft falloff |
| Shadow scale | Exact decimal 0–1; default 1. Shrink the expanded shadow around its center; 0 is invisible |
| Horizontal shadow offset | −250–250; default 0. Positive moves right, negative moves left |
| Vertical shadow offset | −250–250; default 0. Positive moves down, negative moves up |

Hyprland expands by range, scales around the center, then applies the signed
offsets. Range, scale and both offsets affect sharp shadows too. Enabling sharp
edges disables only the soft-falloff control; turning it off restores the
retained falloff. Turning shadows off disables the detailed controls without
erasing them.

Border inclusion is independent of shared border synchronization. It follows
the border each window actually draws, including Window Rules, and makes no
visible difference on a borderless window.

### Add an inner glow

**Inner window glow**, in **Visual effects**, is off by default. Its controls
are in **Window inner glow**:

1. Set **Glow range** to at least 10.
2. Turn on **Inner window glow**.
3. Adjust **Glow falloff**, then choose **Save & apply**.

Range accepts 0–100 and defaults to 10. Falloff is an integer from 1 through 4,
default 3; higher values fade more quickly. Glow colors are not edited by these
controls.

Values 0–9 can be saved only while glow is off. The range remains editable
while off; falloff is retained but disabled. This minimum protects against an
invalid rendered range at low output scales.

If an older saved configuration has glow enabled below 10, raise the range or
turn glow off, then save the repair. Settings shows the original values without
silently replacing them. **Retry apply** cannot use an unsafe saved revision
just because an unsaved draft repairs it. Recovery that would activate the
same unsafe combination is refused too. This protection cannot cover overrides
written in the loaded-last custom Lua file.

### Blur translucent backgrounds

Turn on **Blur backgrounds** in **Visual effects**, then open the **Blur rendering**
card. Blur is on by default; it is visible through eligible translucent
surfaces, not through every opaque application.

| Control | Effect and default |
| --- | --- |
| Blur size | 0–100; default 8. Configured blur radius |
| Blur passes | 0–10; default 1. Hyprland effectively uses 1–8 passes, preserving the saved number |
| Ignore window opacity | On. Prevent window opacity from reducing the blur contribution |
| Optimized blur rendering | On. Enable the optimized path required by global X-ray |
| X-ray floating windows | Off. Let eligible floating-window blur ignore tiled windows beneath it |

Turning blur off retains all its details. X-ray is unavailable unless blur and
optimized rendering are on. A Window Rule can override X-ray per window;
Layer Rules control layer-surface X-ray separately. Larger effective sizes and
pass counts can cost more GPU work.

Use **Blur color modulation** for exact color processing within the blur:

| Control | Range | Default |
| --- | --- | --- |
| Blur brightness | 0–2 | 1 |
| Blur contrast | 0–2 | 0.8916 |
| Blur noise | 0–1 | 0.0117 |
| Blur vibrancy | 0–1 | 0.1696 |
| Dark-area vibrancy | 0–1 | 0 |

Brightness below 1 dims the finished blurred color and noise; above 1 it
brightens the input before the passes. Noise is a fixed spatial pattern, not
animated grain. Vibrancy increases saturation; Dark-area vibrancy has no
independent effect at vibrancy 0, but remains editable. All five choices retain
their values while blur is off and do not disable one another.

These values tune compositor blur, not the shell palette, wallpaper artwork,
or display calibration. Use [Colors](colors.md) for shell colors.

### Blur menus, input methods and special workspaces

The **Blur contexts** card extends the effect to other surfaces:

| Control | Default | Notes |
| --- | --- | --- |
| Blur special workspaces | Off | Blur behind an open special workspace; can add rendering cost |
| Blur pop-up menus | Off | Include eligible pop-ups such as context menus |
| Pop-up transparency cutoff | 0.20 | 0–1; skip pixels below the threshold |
| Blur input methods | Off | Include eligible input-method surfaces, such as candidate windows |
| Input-method transparency cutoff | 0.20 | 0–1; skip pixels below the threshold |

Each cutoff is disabled while its parent switch is off, but keeps its value.
Live mapped pop-ups use the saved cutoff directly. Their snapshot/fade-out
capture has a minimum 0.01 cutoff, which a layer owner's ignore-alpha Rule can
replace. Live input-method rendering uses the saved cutoff without that minimum.

With Hyprland 0.56.2, close and reopen an already-open special workspace after
changing its blur or dimming amount: those values are selected when it opens.
Enabling pop-up, input-method or special-workspace blur can increase rendering
cost.

### Adjust opacity and dimming

Use **Window opacity** for transparency and **Visual effects** /
**Contextual dimming** for darkening. The effects are independent: a window can
be translucent, dimmed, both, or neither.

| Control | Default | What it changes |
| --- | --- | --- |
| Active-window opacity | 1 | Focused windows |
| Inactive-window opacity | 1 | Unfocused windows |
| Fullscreen-window opacity | 1 | True fullscreen windows; maximized windows still use focused/unfocused opacity |
| Dim inactive windows | Off | Darken unfocused windows with a separate black overlay |
| Inactive-window dimming strength | 0.50 | Strength of that overlay, editable while inactive dimming is on |
| Dim parents of modal dialogs | On | Independently darken the parent of an open modal dialog |
| Special-workspace dimming | 0.20 | Darken the ordinary workspace beneath a special workspace |
| Dim-around strength | 0.40 | Darken surrounding content when a Window or Layer Rule enables Dim around |

All amounts range from 0 through 1. Dimming strengths remain saved when their
switch or triggering context is absent. **Dim-around strength** does nothing
without a matching **Dim around** rule; that effect follows the matched window
or layer through fade-out.

A Window Rule's **Disable dimming** suppresses only the inactive-window
contribution, not modal-parent, special-workspace or Dim-around effects. A
Window Rule can also alter the resulting per-window opacity. None of these
controls is tied to border or spacing synchronization.

### Enter precise values

Opacity, dimming and the two transparency-cutoff sliders move in 0.05 increments
and show two decimal places. A valid saved value between those increments is
kept exactly until you move its slider; the edit then uses the slider's grid.

Blur color-modulation values, **Window corner power**, and **Shadow scale**
instead use exact decimal entry. Use a period, for example `0.8916`, within the
displayed range. Do not use spaces, a leading plus sign, exponent notation,
redundant leading zeroes, `.5`, or `1.`. No slider step is imposed, and exact
saved values are not rounded merely by opening Settings. Insignificant trailing
zeroes are not retained after editing.

Invalid text stays in the draft and prevents saving. Correct it, choose
**Discard draft** / **Reset to defaults**, or explicitly **Load current settings**
after a conflict.

## Tune curves and animation rules

Open **Appearance → Animations**. Its master **Animations** switch is on by
default. Turning it off preserves all curves and rules; their details remain
inspectable, but editing them requires turning animations back on. Whole-draft
Discard, Reset and Save remain available.

### Change an animation

1. Choose **Add animation rule**, or **Edit** beside an existing rule.
2. Choose an unused **Animation leaf**: the event or animation family to
   control.
3. Set **Rule enabled**, **Speed**, **Curve**, and a **Leaf-specific style**.
4. Use the direction and amount controls when the selected style offers them.
5. Choose **Back to animations**, then **Save & apply**.

The new rule initially uses the first unused target, with enabled state on,
Speed 8, Curve `default` and Default style. Each of the 34 targets can appear
only once. **Move up**, **Move down** and **Remove** change the local
ordered draft; disabling a rule preserves its speed, curve, style and position
but registers that animation as disabled. Removing a rule removes its explicit
override, allowing the animation tree's inheritance/defaults to apply.

**Speed** accepts a number greater than 0 through 100. Hyprland expresses
animation time in deciseconds: for example, 3 is 300 ms, not a frames-per-second
value. Spring motion also depends on its spring parameters. See the
[Hyprland 0.56 animation reference](https://wiki.hypr.land/0.56.0/Configuring/Advanced-and-Cool/Animations/)
for the tree and curve concepts.

| Targets | Available styles |
| --- | --- |
| windows, windowsIn, windowsOut, windowsMove | Default style; Slide with optional direction; GNOME; GNOME, dynamic; Pop in with optional 0–100% amount |
| workspaces, workspacesIn, workspacesOut, specialWorkspace, specialWorkspaceIn, specialWorkspaceOut | Default style; Fade; Slide; Vertical slide; Slide and fade; Vertical slide and fade. Slide styles have optional direction and 0–100% amount |
| borderangle, shadowangle, glowangle | Default style; Loop; Once |
| layers, layersIn, layersOut | Default style; Fade; Slide with optional direction; Pop in with optional 0–100% amount |
| Other targets | Default style |

The complete target list is: `global`, `windows`, `layers`, `fade`, `border`,
`borderangle`, `shadowangle`, `glowangle`, `workspaces`, `zoomFactor`,
`monitorAdded`, `layersIn`, `layersOut`, `windowsIn`, `windowsOut`, `windowsMove`,
`fadeIn`, `fadeOut`, `fadeSwitch`, `fadeShadow`, `fadeGlow`, `fadeDim`,
`fadeLayers`, `fadeLayersIn`, `fadeLayersOut`, `fadePopups`, `fadePopupsIn`,
`fadePopupsOut`, `fadeDpms`, `workspacesIn`, `workspacesOut`, `specialWorkspace`,
`specialWorkspaceIn`, and `specialWorkspaceOut`.

### Tune an existing custom curve

Under **Custom curves**, choose **Edit** beside a saved curve. For a Bezier
curve, change **Point 1 x**, **Point 1 y**, **Point 2 x** and **Point 2 y**, each
from −1 through 2. For a Spring, edit **Stiffness**, **Dampening** and **Mass**;
each must be greater than 0.5 and no greater than 1,000,000. Use **Back to
animations** and **Save & apply** when finished.

The editor can tune and reorder existing curves, but cannot add, remove,
rename, or change their type. An empty list is therefore usable with the built-in
`default` and `linear` choices, not a missing creation button. If a saved
configuration already has a pending curve-structure change, its curves and
dependent animation rules stay together for the next sign-in; staging does not
add structural editing to this page.

The `default` and `linear` names are always offered once. An existing custom
curve with either name is labeled **custom override**, and managed rules use
its authored type. Other custom curves appear by saved name.

## Understand the preview

The pinned **Window preview** is illustrative and never changes live windows.
It uses a fixed Dwindle story: one full-width tile splits into two equal tiles,
settles, then closes. Use **Pause motion** / **Play motion**. Disabling
**Animations** leaves a stable image.

The illustration compares basic borders, corners, blur/shadow switches,
focused/unfocused opacity and inactive dimming. During opening, the original
tile moves toward inactive opacity and gains the chosen dimming overlay; the
new tile uses active opacity. The single-window state has no inactive overlay.

It does not evaluate Window Rules or reproduce custom curves, animation speeds,
styles/order, corner power, precise shadow geometry or inner glow. Blur tuning,
X-ray, menus/input methods, true fullscreen, modal/special-workspace and
Dim-around contexts are not simulated either. Its accessible text reports
detailed values—or an invalid draft—without claiming to render them. Use a real
window after saving to judge the result. The four-layout demonstration is on
[Windows & Layout](windows-layout.md).

## Draft, save, and apply

**Visuals** and **Animations** share one draft. Navigation between tabs or
Settings pages preserves it; it is not saved automatically.

| Action | Result |
| --- | --- |
| Discard draft | Restore the current loaded baseline without writing |
| Reset to defaults | Prepare defaults for direct visual controls, retain synchronized geometry, restore the saved curve collection, and clear authored animation rules |
| Save & apply | Save the complete valid Appearance draft, apply reloadable settings, and stage any remaining configuration for the next normal sign-in |
| Load current settings | Explicitly discard a conflicted draft and load the newer saved configuration |

Reset is a draft action: save it to make it persistent. It does not reset shell
colors or scheduling, turn off synchronization, delete saved curves, or edit
`user-custom.lua`. Direct defaults are listed with the controls above. Default-valued
overrides are removed rather than pinned as redundant copies.

Saving happens before activation. If Apply or staging fails, your choices may
be saved without being active or ready for the next sign-in. Read the status:
**Retry apply** retries the exact saved whole-compositor revision, including
one saved from another page, without saving an unsaved draft or creating a new
revision.

Successful reloadable changes can take effect now while startup/session-only
choices remain staged. Staged does not mean active: Settings distinguishes
that from a configuration later observed at startup and from reload-verified
state. HyprShelld does not restart the compositor or sign you out.

The sidebar marks a retained draft **Unsaved**. A newer compositor save changes
that to **Review**; your draft is kept, not silently merged over the newer
configuration. Choose **Load current settings** only when ready to discard it.
Display tests, synchronization changes and other compositor operations can
temporarily lock editing or saving.

## Restore the last working configuration

**Restore last working configuration** opens a confirmation, with Cancel
available before any change. This restores the last verified
**whole-compositor** configuration—not just Appearance—and can replace pending
Displays, Input, Windows & Layout, Workspaces and Rules choices too.

A confirmed recovery saves a new revision and applies it when safe. Cancellation
does nothing; an uncertain recovery response is not automatically retried.
Current shared border and spacing settings are reasserted if their respective
synchronization switches remain on.

Managed state normally lives in
`~/.local/state/hyprshelld/compositor/desired.json` and
`~/.local/state/hyprshelld/compositor/last-good.json`; XDG overrides may change the base
directory. Do not edit those files as a normal settings workflow. See
[Displays](displays.md) for managed file locations and
[Troubleshooting](troubleshooting.md) for recovery guidance.

## Troubleshooting

- **Controls are unavailable:** read the status at the top. Finish an active
  display test, resolve a draft conflict, or use **Refresh**. If the page reports
  an unavailable or incompatible settings catalog, do not force-write files;
  use matching installed Settings and compositor-service versions. Other
  Settings pages may remain usable.
- **A saved effect is not visible:** check the Apply status, its parent switch,
  the relevant translucent/special/fullscreen context, and any Window/Layer
  Rules or custom Lua overrides.
- **The shell and windows differ:** check each synchronization group's status
  and whether an override is intentional. A shell save can succeed while
  compositor synchronization remains unavailable.
- **Save is unavailable:** finish every invalid numeric field, curve and rule
  on both tabs, repair an enabled glow range below 10, and resolve conflicts or
  an unsettled synchronization operation.
- **The preview does not reflect a detailed effect:** it is an illustration;
  use the scope described above rather than treating it as live confirmation.

Continue with [Windows & Layout](windows-layout.md),
[Window and Layer Rules](rules.md), or the [user guide](index.md).
