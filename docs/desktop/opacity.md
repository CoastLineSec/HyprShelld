# Window opacity and dimming

[User guide](../index.md) · [Appearance](../appearance.md)

Open **Settings → Appearance**. [Check managed window settings](window-borders.md) first.

## Adjust opacity and dimming

Use **Window opacity** for transparency and **Visual effects** /
**Contextual dimming** for darkening. A window can use either effect or both together.

| Control | Default | What it changes |
| --- | --- | --- |
| Active-window opacity | 1 | Focused windows |
| Inactive-window opacity | 1 | Unfocused windows |
| Fullscreen-window opacity | 1 | True fullscreen windows. Maximized windows still use focused/unfocused opacity |
| Dim inactive windows | Off | Darken unfocused windows with a separate black overlay |
| Inactive-window dimming strength | 0.50 | Strength of that overlay, editable while inactive dimming is on |
| Dim parents of modal dialogs | On | Independently darken the parent of an open modal dialog |
| Special-workspace dimming | 0.20 | Darken the ordinary workspace beneath a special workspace |
| Dim-around strength | 0.40 | Darken surrounding content when a Window or Layer Rule enables Dim around |

All amounts range from 0 through 1. Dimming strengths remain saved when their
switch or triggering context is absent. **Dim-around strength** does nothing
without a matching **Dim around** rule. That effect follows the matched window
or layer through fade-out.

A Window Rule's **Disable dimming** suppresses only the inactive-window
contribution. Modal-parent, special-workspace and Dim-around effects remain independent. A
Window Rule can also alter the resulting per-window opacity. None of these
controls is tied to border or spacing synchronization.

## Enter precise values

Opacity, dimming and the two transparency-cutoff sliders move in 0.05 increments
and show two decimal places. A valid saved value between those increments is
kept exactly until you move its slider. The edit then uses the slider's grid.

Blur color-modulation values, **Window corner power**, and **Shadow scale**
instead use exact decimal entry. Use a period, for example `0.8916`, within the
displayed range. Do not use spaces, a leading plus sign, exponent notation,
redundant leading zeroes, `.5`, or `1.`. No slider step is imposed, and exact
saved values are not rounded merely by opening Settings. Insignificant trailing
zeroes are not retained after editing.

Invalid text stays in the draft and prevents saving. Correct it, choose
**Discard draft** / **Reset to defaults**, or explicitly **Load current settings**
after a conflict.

[Save or recover changes](appearance-recovery.md)
