# Bar layout and shared borders

[User guide](../index.md) · [Bar](../bar.md)

Open **Settings → Desktop & panels → Bar**. Placement changes save automatically. Drag a slider to see the preview and release it to save. Keyboard adjustments save as you make them. **Reset** affects only the current card.

## Choose a display

Leave **Standalone bar display** on **All displays** or select a connector such as **DP-2**. The others regain the reserved space. If you unplug a chosen display, the bar returns when you reconnect it. Select **All displays** to bring it back sooner.

Each monitor can have one bar and one dock on different edges. On [connected frame](dock.md) displays, **Frame → Bar edge in frame** takes priority. Other displays use the standalone selection.

## Choose when to hide or attach the bar

| Standalone bar visibility | Behavior |
| --- | --- |
| Always visible (default) | Keeps room for the bar. |
| Auto-hide | Move to the edge to reveal it. |
| Hide on overlap | A window reaching the bar hides it. Move the window clear, switch workspaces or reveal the bar at the edge. |

An open panel keeps the bar visible. In **Placement**, **Automatic** floats the bar until you maximize a window. **Always attached** spans the edge even on empty workspaces. On a regular workspace the two outer corners stay square.

### When a window is maximized

The bar spans the edge with square corners and releases its floating margins. The dock attaches to its own edge. Revealing an auto-hidden dock temporarily shrinks the maximized window. Restoring the window returns that display to its usual layout.

Fullscreen leaves the whole display to the window, including the edge targets.

## Change the bar height

Use **Size → Bar height**. The range is 24–96 logical pixels, initially 46. Borders wrap the content body. A 40-pixel bar with a 5-pixel border uses 50 pixels in total.

## Customize shared spacing

**Inner spacing** separates the bar and windows. **Outer spacing** adds space along the screen edges. Both accept 0–32 logical pixels. Reset restores 8 inner, 12 outer and synchronization on.

**Sync Hyprland window spacing** uses those values for window gaps too. Turn it off to set independent gaps under **Appearance → Visuals → Window spacing**. Older profiles can retain separate gaps until you opt in.

With a connected top bar and active synchronization, **Inner spacing** also separates the frame from tiled windows. Maximized windows sit flush. An explicit workspace gap adds to the reserved space. Hyprland positions floating windows separately.

## Customize the shared border

Open **Bar → Shared shell border**.

- Toggle **Show border** to hide the line without losing its size.
- Set **Border width** from 0 to 20 logical pixels, initially 1. This also applies to both launcher modes.
- Set **Corner radius** from 0 to 20, initially 19. The launcher keeps its own shape.
- **Sync Hyprland window borders** shares the width and radius. Hiding the line also sets synchronized window border width to zero. Reset enables the border and synchronization and restores the default dimensions.

Both synchronization options need [managed Hyprland settings](../getting-started.md#before-managing-hyprland) to change windows. Without management, the shell still uses your choices. If a window control is dimmed, check its sync switch first.

### Change the border color

In [Appearance → Colors](../colors.md), choose the light or dark palette under **Color roles**. Select **Text and outlines → Outline**, choose **Use color** and **Save colors**. Other controls that use Outline also change. Hyprland window border colors stay independent.
