# Window borders, spacing and corners

[User guide](../index.md) · [Appearance](../appearance.md)

## Before changing window effects

The **Visuals** and **Animations** tabs share one managed Hyprland draft.
Discard, Reset, Save, conflict handling, and recovery apply to that whole draft,
not to the separate shell color and scheduling preferences.

Managed controls require HyprShelld to manage the Hyprland entrypoint and have
a usable current configuration. If they are unavailable, read
[Before managing Hyprland](../getting-started.md#before-managing-hyprland) before
deciding whether to take control in **Displays**. Appearance never starts that
process implicitly. Settings shows the managed choices. Your loaded-last `user-custom.lua` can override them.

## Visual choices

Use **Visuals** for window geometry and effects. Use **Animations** for motion.
Make a small change, choose **Save & apply**, then check a real window. The
illustration explains relationships, but is not a test of compositor rendering.

The controls below use logical pixels. Disabled dependent controls keep their saved values.

### Match window borders and spacing to the shell

HyprShelld normally synchronizes window border thickness and corner radius
with **Bar → Shared shell border**, and window gaps with Bar's shared spacing.
These controls show **Controlled by HyprShelld** while synchronized.

1. Change the shared values on [Bar](../bar.md) to keep the shell and windows
   aligned.
2. To make only window borders different, return to **Appearance → Visuals →
   Window style** and choose **Override window borders**.
3. To make only window gaps different, choose **Override window spacing** in
   **Window spacing**.
4. Edit the now-unlocked values and choose **Save & apply**.

Finish or discard any Appearance draft before changing a synchronization
source. Source buttons save immediately. Each **Sync with HyprShelld** button restores only its own
group. Changing the border source does not change the spacing source.

| Control | Range and default without synchronization |
| --- | --- |
| Border thickness | 0–20, default 1 |
| Corner radius | 0–20, default 0 |
| Inner window gaps | Separate Top, Right, Bottom and Left integers, default 5 on each side |
| Outer window gaps | Separate Top, Right, Bottom and Left integers, default 20 on each side |

New shared shell preferences instead use an enabled 1-pixel border, radius 15,
inner spacing 8 and outer spacing 12. Synchronized inner gaps use the shared
value on all four sides. Outer gaps use it on the right, bottom and left, with
top 0 because the Bar reservation already supplies that space. Hiding the
shared border line makes the window border width 0 without forgetting the
saved width or radius.

The Bar can still attach to a covering maximized window when normal gaps are
overridden. The managed maximize rule must be active before relying on that
window being gapless. True fullscreen and maximized windows are different
states. See [Bar placement](../bar.md).

Synchronization applies reloadable values from a usable managed session
baseline and keeps unrelated next-sign-in changes staged. Without that baseline,
saved values may wait for activation. The Bar can keep using its saved
style even when compositor management is unavailable. It does not take over
Hyprland. Read the group status and use **Retry synchronization** when offered.
A failed update keeps the last verified window appearance.

### Shape window corners

**Window corner power** accepts an exact decimal from 2 through 10, default 2.
At 2 the corner is circular. Higher values make it squarer. Hyprland also
multiplies the radius by half the power, so increasing it changes the effective
geometry and curve style.

Power is independent of synchronized borders and stays editable at radius 0.
A [Window Rule](../rules.md) can supply a nonzero radius while inheriting the global
power. Fractional power is rendered more precisely than Hyprland's integer
corner hit testing, so the pointer/resize boundary can be a coarser
approximation of the visible curve.

A window already closing can finish its fade from a snapshot captured before
the change. Judge a new corner setting on a window that is still open.
