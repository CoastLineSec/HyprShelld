# Tune a tiling layout

[User guide](../index.md) · [Windows & Layout](../windows-layout.md)

Choose a tab under **Layout-specific behavior**. Save the settings and
open fresh windows on a workspace using that layout to judge the result.

## Dwindle

A **New-window split ratio** of 1 divides the space equally. Increase
**Horizontal split threshold** if side-by-side windows feel too narrow.
**Split the active window** gives the focused window priority over the
one under the pointer.

Choose **Forced split direction** to favor a side. **Choose split from
pointer position** takes priority when enabled. Use **Preserve split
orientation** to keep existing splits stable or **Keep manual preselection**
to reuse your next-window direction.

## Master

The master starts on the left with 55% of the space. Adjust **Master-area
share** and **Master position** first. When centered, the master normally
waits until two stack windows are present. Adjust **Windows before centered
master** and **Centered-master fallback** to change that.

Choose **New-window role → Stack** to keep your main window in place.
Enable **Keep master placement when alone** to retain its size after
closing the stack. Leave **Ignore reserved side edges** off to respect
space reserved by shell surfaces.

## Scrolling

Try **Default column width** at 0.5 for two columns across. **Fill
one-column workspaces** can still expand a lone column. Enable **Follow
focused columns** and adjust **Minimum visible share** to decide when
the view moves. Choose whether to center the focused column or fit it
into view.

On 0.57.2, search [All Hyprland options](options.md) for
`scrolling:explicit_column_widths`. Enter a comma-separated list between
0.05 and 1, such as `0.25, 0.5, 1`. The preview shows each width. These
presets are for column resizing. The default width stays independent.

## Constrain a single window

Set **Single-window aspect ratio** to 16 and 9 for a widescreen shape.
Set both values to zero to clear the limit. A single zero blocks saving.

Enable **Apply size rules to tiled windows** to honor minimum and maximum
sizes from [Window Rules](../rules.md). A constrained window sits centered
inside its tile. Maximized and fullscreen windows ignore the maximum.
**Allow pinned windows to go fullscreen** lets a window unpin temporarily
and restores its pin afterward.
