# Bar and widgets

[User guide](index.md) · [Desktop](desktop.md)

Start with **Settings → Desktop & panels → Bar**. The bar starts at the top of every display. Try the **Maximized** switch in the pinned preview to see how a window affects the layout. The preview uses sample apps. You can customize the bar while managing your own Hyprland configuration.

## Switch windows

Click the HyprShelld logo on the bar to see windows on that display. Choose a window with the mouse or use the arrow keys and **Enter**. Press **Esc** or click the background to close the overview. You can also bind the Hyprland global shortcut `hyprshelld:overview`.

The overview requests individual window previews while open. If a preview is unavailable, use the app icon and window title to identify the window.

## Open Control Center

Click the sliders at the end of the bar. Drag a slider to change brightness or output volume, or click the speaker to mute. The Wi-Fi or Network, Bluetooth, Night Light and Layout tiles open their pages in Settings. Unavailable devices leave the corresponding sliders disabled.

Switch **Dark mode** or **Connected frame** here. If appearance follows a schedule, choose **Automatic** to manage it in Settings. If the notification area is available, click it for the full list. The power icon opens session controls. Press **Esc** to close the panel.

## Build your bar

1. Open **Apps & accounts → Components → Bar Widgets**. Enable a widget or choose **Add to Bar**.
2. In **Desktop & panels → Widgets**, choose **Start**, **Center** or **End** to append it to that region. **Earlier** and **Later** move it within the region, skipping disabled widgets.
3. Choose **Configure…** beside the copy you want to customize. Use **Save** in the editor. Moving the widget keeps its preferences.
4. Click a widget to open its panel. Move across the gap to use it. Most panels close when you move away or switch windows. Press **Esc** to dismiss one immediately.

<a id="change-the-bar-height"></a>
<a id="customize-shared-spacing"></a>

Try [auto-hide and shared borders](desktop/bar-layout.md) or [connect your bar and dock in a frame](desktop/dock.md). A bar and dock can each occupy a different edge on the same display.

## Pick a widget

<a id="adjust-microphone-gain-and-choose-an-input"></a>
<a id="adjust-volume-and-choose-an-output"></a>
<a id="arrange-system-monitor-sections"></a>
<a id="check-drive-health"></a>
<a id="choose-a-graphics-card"></a>
<a id="control-media-playback"></a>
<a id="control-night-light"></a>
<a id="customize-media-player"></a>
<a id="customize-the-system-tray"></a>
<a id="customize-the-workspace-switcher"></a>
<a id="inspect-memory-usage"></a>
<a id="join-or-switch-wi-fi-networks"></a>
<a id="keep-the-desktop-awake"></a>
<a id="monitor-cpu-and-memory"></a>
<a id="monitor-hardware-sensors"></a>
<a id="monitor-storage"></a>
<a id="monitor-top-applications"></a>
<a id="open-the-power-menu"></a>
<a id="read-active-notifications"></a>
<a id="see-how-much-cpu-a-virtual-machine-uses"></a>
<a id="show-connected-devices-or-battery-percentages"></a>
<a id="show-mini-graphs-on-the-bar"></a>
<a id="show-the-active-window"></a>
<a id="switch-bluetooth-adapters"></a>
<a id="switch-keyboard-layouts"></a>
<a id="use-the-system-tray"></a>

| I want to… | Guide |
| --- | --- |
| Change workspaces or control a window | [Workspace Switcher and Active Window](desktop/windows.md) |
| Switch language or show lock keys | [Keyboard Layout](desktop/keyboard-widget.md) |
| Show a separate date or browse events | [Date & Time](desktop/clock-widget.md) |
| See which apps use my screen, microphone or camera | [Privacy Indicator](desktop/portals.md#check-screen-microphone-and-camera-use) |
| Check a forecast | [Weather](weather.md) |
| See performance graphs and sensor readings | [System Monitor](desktop/monitor.md) · [Graphics](desktop/gpu.md) · [Drives](desktop/storage.md) |
| Connect a headset or change the output | [Bluetooth](desktop/bluetooth.md) · [Audio and Microphone](desktop/audio.md) |
| Join Wi-Fi or view traffic | [Network](desktop/network.md) |
| Pause playback or hide a tray icon | [Media Player and System Tray](desktop/media-tray.md) |
| Read an earlier alert | [Notifications](desktop/notifications.md) |
| Warm the display or keep it awake | [Night Light](appearance-automation.md) · [Power and Keep Awake](desktop/power.md) |

## Jot down a note

Add **Scratch Pad**, click the pencil and type. The dot means there's text. The same local note follows you across displays and restarts. Choose **Open in Notepadd** for a larger editor or **Save As…** to pick a file. **Clear** asks before removing the note everywhere. [Keep a quick note](notepadd.md#keep-a-quick-note).

## Why is there an exclamation mark?

A component failed to restart. Open **System → Desktop services**, select the affected service and choose **Restart**. The warning clears when recovery succeeds. If the bar itself disappears, restart **Bar** there. [Check service status](managing.md#check-status).
