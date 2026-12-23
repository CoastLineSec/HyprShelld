# Bar

[User guide](index.md) · [Settings basics](settings.md)

The bar shows the workspaces on its display and provides a quick way to open Searchd. Use **Settings → Bar** to adjust its placement, size, spacing, border,
and workspace indicators. You can save these shell preferences without letting
HyprShelld manage your Hyprland configuration.

Bar layout changes save automatically. Use **Save** in a widget editor to apply its changes.
Each card's **Reset** saves only that card's defaults. The pinned **Desktop
preview** uses sample workspaces and applications, not your live session.
Its **Maximized** switch shows how the selected placement looks with a maximized window.

## What the bar shows

By default, the bar appears at the top of every active display. It shows configuration
availability, the **Launcher** button, **Workspace Switcher**, **Media Player** during playback,
the **Date & Time** widget, the **System Tray**, **Network**, **Bluetooth**, the **Audio** speaker, the **Microphone** button,
the **Notifications** bell, **Power** and the display name.
By default, Date & Time sits in the center and the bell sits on the right. The
Launcher button opens your preferred [Searchd mode](launcher.md) on that display.
A **!** badge means a shell component needs attention.

Use **Settings → Components → Bar Widgets** to enable or disable the Launcher
button, Workspace Switcher, [Active Window](#show-the-active-window),
[Keyboard Layout](#switch-keyboard-layouts), [Scratch Pad](#jot-down-a-note),
[System Monitor](#monitor-cpu-and-memory), Media Player, Date & Time, System Tray, Network,
Bluetooth, Audio, Microphone, Notifications or Power. Disabling one keeps its saved preferences and
placement. The bar itself does not take keyboard focus: use the pointer or
your configured [Hyprland shortcuts](keyboard-shortcuts.md) for desktop actions.

You can move the pointer from a widget into its panel, including across the
gap on a floating bar. The keyboard layout picker, media player, calendar, tray, system monitor,
network, Bluetooth, audio and microphone panels, and notification center close
when you switch windows or move off both the bar and panel for a moment.
Your first click goes to the application. This works on standalone bars and
connected frames.

In **Widget order**, choose **Configure** beside Date & Time to set the face,
date format and click action for that clock. A combined clock can display the
time and date in either order, side by side or stacked. A stacked clock can
emphasize either part. New clocks on a fresh installation open a month calendar
on the display you click. Existing clocks keep their saved click action on
upgrade. Choose **Calendar** under **Click
opens** to use the month view on any face. A dot marks days with events
from the calendars you selected for that clock. Local events are on by
default. Choose **Shared calendars** to include read-only CalDAV events.
Select a day to read its agenda and choose **Back** to return to the month.

The calendar detaches from a standalone bar and clears a revealed dock. In a
connected frame, a centered clock opens against the bar. A clock in a corner
opens against both rails, and an incoming banner stacks beneath the calendar.
[Calendar controls](time.md#browse-the-month-from-the-bar)

On a left or right bar, the clock stacks the hour above the minutes. Seconds
and AM/PM each get a line when enabled. The compact date stacks month and day in
regional order. Hover over the widget for the full date and time. Workspace indicators run from top to
bottom, with names and application icons upright beneath their indicator.
Long names shorten to fit the bar. If the list outgrows its space, you can
scroll through it, and switching workspaces brings the active one into view.
The launcher, speaker and notification bell also stay upright. The dot on a bell
with active notifications appears at its upper right. The same layout appears
in a connected frame and in the Bar preview. The monitor name and the
service-health indicator also stay upright on side bars. Long monitor names
may appear in a compact form to fit the bar, with their full name available
to accessibility tools.

## Choose which display shows the standalone bar

Open **Settings → Bar → Standalone bar display**. Leave **All displays**
selected to show the bar everywhere, or choose a connector such as **DP-2**.
Windows on the other displays regain the space the bar reserved. The Desktop
preview shows how the choice affects the display containing Settings.

When the selected display disconnects, Settings marks it **disconnected**.
Bard keeps the choice and restores the bar when that connector returns.
Choose **All displays** or **Reset** to show the bar everywhere again.

This setting also applies when the standalone dock is visible. The dock keeps
its own placement. On displays selected in **Frame → Connected frame display**,
the frame supplies the bar on the edge selected under **Frame → Bar edge in frame**. Other displays use your standalone selection.

If the bar occupies a dock edge on the same display, **Dock** shows which
edge is in use. Choose **Bar placement…** to review the standalone bar edge.
In a connected frame, **Bar edge in frame…** takes you to the matching
control on the Frame page. Opening either link keeps the current layout.

## Hide the standalone bar automatically

Open **Settings → Bar → Standalone bar visibility** to choose how each display's bar uses its edge.

- **Always visible** reserves space for the bar. This is the default.
- **Auto-hide** reveals the bar when you move the pointer to its edge.
- **Hide on overlap** keeps the bar visible until a window on that display's visible workspace reaches it. Moving the window clear or switching to a clear workspace brings the bar back. You can also reveal it at the edge while the window overlaps it.

Both hiding modes let ordinary windows use the bar's space. A maximized window keeps the bar attached and visible until you restore it or enter fullscreen. An open widget panel keeps the bar visible. When you close the panel and move the pointer away, the selected visibility mode takes effect again. **Reset** restores **Always visible**. Connected-frame displays use their frame layout.

## Reorder bar widgets

Open **Settings → Bar → Widget order**. Beside a widget, choose **Start**,
**Center** or **End** to move it to the end of that region. Use **Earlier**
or **Later** to adjust its position within the region. The preview and the
bar on each selected display update when the change saves. Bard restores
the placement after a restart.

Each widget keeps its settings when moved. **Earlier** and **Later** skip
disabled widgets. For Date & Time, **Separate widgets** gives the time and date
their own positions and visibility controls. Choose **Combine here** beside
either entry to bring them back together at that position.
[Place the time and date separately](time.md#place-the-time-and-date-separately)

To enable a disabled component, open **Settings → Components → Bar Widgets**.
A missing or changed package makes its saved bar layout read-only until the
component is restored or reviewed.

## Jot down a note

Under **Settings → Components → Bar Widgets**, choose **Add to Bar** for
**Scratch Pad**. Click the pencil and start typing. The note saves locally
with Notepadd closed. Press **Esc** or click another window to dismiss the
panel. You can pick up the same note on another monitor or after a restart.

Choose **Open in Notepadd** to edit in a full window. From there, choose
**Notes → Save to Notes** to [keep a named note](notepadd.md#organize-local-notes).
**Save As…** in the widget opens
Notepadd’s file picker. **Clear** asks before removing the note from all
displays. See [Keep a quick note](notepadd.md#keep-a-quick-note) for saving,
storage and handling simultaneous edits.

The pencil shows a dot when the note contains text. To hide the dot, open
**Settings → Bar → Widget order**, choose **Configure…** beside Scratch Pad
and turn off **Show note indicator**.

## Show the active window

Open **Settings → Components → Bar Widgets** and choose **Add to Bar** for
**Active Window**. This optional widget shows the app icon, the app name and
the current window title. To move it or change its appearance, open
**Settings → Bar → Widget order** and select **Configure…** beside Active Window.

Use **Monitor scope** to decide which window the widget follows.

- **This monitor** is the default. Each display keeps the last focused window
  on its visible workspace. For example, a browser on one screen stays on
  that bar while you work in an editor on the other.
- **Global** follows the focused window across displays. With the editor
  focused, every bar showing that widget displays the editor.

The widget collapses when there is no matching visible window.
Turn off **Show window title** to hide document names and page titles in
the widget, its tooltip and its screen reader label. The preview in Settings
uses an example document.

On a horizontal bar, the default **Stacked** layout puts a smaller app name
above a larger title. Use **Emphasis** to make the app name larger or give
both lines equal size. **Stack alignment** offers left, center and right.
Choose **Horizontal** to put both on one line. You can hide the icon and
set **Maximum width** from 100 to 500 pixels. Hover to read truncated text.
Side bars keep the icon upright and show the app name and any enabled title
on hover.

### Control the displayed window

Right-click **Active Window** on a bar or frame. The menu acts on the
window shown by that widget, including when it belongs to another monitor.
If the widget switches to a different window, the menu closes.

- **Maximize** fills the available work area. **Restore** returns the
  window to its previous size. These controls require Hyprland or Wayland
  to identify that exact window.
- **Float** lets you position the window freely. **Tile** returns it to
  Hyprland’s tiling layout.
- **Move to workspace…** lists destinations on the window’s monitor first,
  followed by those on other monitors. Choose an existing workspace or
  **New workspace** to use the first free number. You stay on the current
  workspace.
- **Close window** asks the app to close just that window. The app may
  prompt you to save your work.

Use the arrow keys and **Enter** to choose an action. **Left** goes back
from the workspace list. **Escape** dismisses the menu.

## Keep the desktop awake

Choose **Settings → Components → Bar Widgets → Keep Awake → Add to Bar**.
Click the coffee cup to start a session. By default it requests both display
and automatic suspend inhibition for **one hour**. The cup fills when active.
Click again to stop. All bar and frame copies share one session.

Right-click or press and hold the cup to see the current request and remaining
time. Choose **15 minutes**, **30 minutes**, **1 hour**, **2 hours** or
**Until turned off**. Choosing a duration restarts the timer from now using
this widget’s scope. It leaves the saved one-click duration unchanged.

Under **Settings → Bar → Widget order**, choose **Configure…** next to
Keep Awake. Each widget has its own **Default duration**, **Prevent** and
**Bar display** preferences. Choose **Icon and remaining time** for a
countdown or ∞ for an untimed session. **Restore defaults** returns to the
one-hour, both-actions, icon-only setup.

| Prevent | What the shell requests |
| --- | --- |
| Display sleep | Ask Hyprland to keep the display awake through Wayland. |
| Automatic suspend | Inhibit the automatic idle action configured in systemd-logind. |
| Display sleep + suspend | Request both together. If either is unavailable, the combined session cannot start. |

**Automatic locking can also pause.** Hypridle honors idle inhibitors, so
other actions that share its idle timers can be affected. **Lock** the
desktop yourself before walking away. Manual lock, suspend, hibernate and
shutdown remain available under the usual [lock policy](lock-login.md#choose-automatic-locking).
Other programs that ignore inhibition can still turn off displays or request
sleep. Keep Awake does not override laptop lid or critical battery actions.

Fullscreen and auto-hide leave a session running. Locking, removing the last
Keep Awake widget or stopping the bar ends it, including an untimed session.
Timed sessions count time spent asleep. If a request fails, open the panel
to see the reason. A failed replacement leaves the previous session running.

## Control Night Light

In **Settings → Components → Bar Widgets**, choose **Add to Bar** for
**Night Light**. Click its icon to turn filtering and scheduled dimming on
or off. Right-click or press and hold to see the current temperature, software
brightness and next change. The slider adjusts the saved night temperature.
Choose **Night Light settings** to set up a
[sunset routine](appearance-automation.md#apply-the-sunset-routine).

With an active schedule and an upcoming change, **Warm now** applies the
night temperature and brightness immediately. **Pause** clears both effects.
Use **Resume schedule** to end either override early. Overrides expire at the
next scheduled change or when the service restarts. They leave the saved
schedule and light/dark mode alone.

Under **Settings → Bar → Widget order**, choose **Configure…** to show just
the icon or include the applied temperature. On side bars the temperature
appears below the icon.

## Switch keyboard layouts

In **Settings → Components → Bar Widgets**, choose **Add to Bar** for
**Keyboard Layout**. By default the widget follows Hyprland’s main keyboard.
To keep it on a specific keyboard, open **Settings → Bar → Widget order**,
choose **Configure…** beside Keyboard Layout and select the keyboard by name.
The appearance example uses the US layout and shows any enabled lock badges.
The text below the keyboard selector shows the last reported layout when
available. Use **Refresh** after connecting a new device. Choose **Follow main
keyboard** to return to automatic selection.

Use **Duplicate** to put two keyboards on the bar. Each copy starts with the
same settings. Configure the copy to choose its own device, display and lock
badges. **Remove…** deletes an extra copy after confirmation. **Keyboard
profiles** opens the [per-device settings](input.md#customize-one-keyboard).

The tooltip and picker identify the keyboard. Switching affects that keyboard’s
active layout and leaves your saved layouts, variants and startup defaults
intact. Hyprland may make the switched keyboard the main one. Widgets set to
follow main will reflect that change.

If a selected keyboard goes offline, the widget clears its layout and lock
badges and waits for the same Hyprland name to return. It never falls back to
another keyboard. Names can change when identical devices reconnect in a
different order. Check the assignment after reconnecting them. Names that
Hyprland treats as commands, such as `all`, cannot be selected individually.

- Click to cycle through the layouts. The last one wraps to the first.
- Right-click or press and hold to open the picker. Select a layout by
  its code and variant, or use the arrow keys and **Enter**. **Escape**
  closes the picker. With only one layout, a click opens the picker too.
- Choose **Input settings**, then **Keyboard layouts…** on the Global tab to
  [add layouts, preview keys or set a switching shortcut](input.md#change-keyboard-layout-or-use-an-xkb-keymap).
  If the keyboard is unavailable or has a custom keymap without selectable
  layouts, the picker still offers this shortcut. If the active keymap name
  disagrees with the compiled layout for the reported position, the widget
  shows a dash in place of the code and disables switching. The picker shows
  the active name.

Under **Settings → Bar → Widget order**, choose **Configure…** beside
Keyboard Layout. **Bar display** offers the layout code, the layout name,
a keyboard icon, or the icon and code together. On a side bar the text
stays upright, names shorten to codes and the icon sits above the code.
Repeated codes include their position in the list. For example, with
US, German and US Dvorak, the two US layouts read **US·1** and **US·3**.

Turn on **Show Caps Lock** or **Show Num Lock** to show an **A** or **1**
badge while that lock is on. Both options are off by default. The picker
shows both lock states regardless of the bar preferences. An unavailable
state means Hyprland did not report it. **Restore defaults** returns the
widget to **Follow main keyboard** and the layout code with both badges disabled.

## Monitor CPU and memory

In **Settings → Components → Bar Widgets**, choose **Add to Bar** for
**System Monitor**. It uses the optional [hyprhwmon service](installation.md).
The default view shows CPU and memory percentages. Click the widget to see
both readings, used and total memory in GiB, and the last minute of activity.
The graphs use the same 0–100% scale. The newest reading is on the right.

Open **Settings → Bar → Widget order → Configure…** beside System Monitor.

- **Bar readouts** lets you show CPU, memory, GPU, CPU and memory, or all
  three. Choose the [panel sections](#arrange-system-monitor-sections)
  separately.
- **Bar display** offers icons alone, percentages, memory used in GiB or
  [mini graphs](#show-mini-graphs-on-the-bar).
  With values visible, you can choose which part comes first, emphasize the
  icon or value and stack them with left, center or right alignment. Side bars
  keep the text upright and stack it when space is tight.
- **Refresh rate** shows every sample by default. You can limit updates to
  once every two or five seconds. The widget waits for the next sample and
  leaves the service’s sampling rate unchanged.
- Turn off **Show panel graphs** for a smaller panel with just the readings. You
  can still expand **Logical CPUs** and **Memory details**.
- **CPU temperature**, **CPU frequency** and **Logical CPUs** are on by
  default. **Virtual machines** is off until you enable it.

The preview uses example values. On the bar, a dash means a reading is pending
or unavailable. If the service stops, the panel explains what is missing and
reconnects automatically. The widget keeps its history in memory and clears it
on disconnect, when you lock the session or when no bar shows the widget.

### Show mini graphs on the bar

Choose **Graphs only** or **Graphs and percentages** under **Bar display**.
The graphs follow **Bar readouts** in CPU, memory, GPU order. A dot marks the
latest sample on the right, or at the bottom on a side bar. A dash means no
measurement is available. A line at the baseline means measured zero usage.

- **Graph width** sets the length of each graph along the bar. Choose 32,
  48, 64 or 80 pixels. The default is 48.
- **Graph history** shows the last 15, 30 or 60 seconds. The default is
  30 seconds. The panel keeps its one-minute history even if you choose a
  shorter interval for the bar.
- With percentages, choose which comes first and which to emphasize. On
  top and bottom bars, put the two side by side or stack them. Side bars
  normally stack them and keep the percentage upright. Align the stack
  left, center or right.

On a crowded bar, graphs shorten to fit. Percentages may move below the
graph on horizontal bars or beside it on short side bars. The requested
size and layout return when there is room.

Each widget remembers these choices, even when you switch back to icons.
**Show panel graphs** only affects the open panel. Both views use the same
hyprhwmon samples.

### Arrange System Monitor sections

In **Settings → Bar → Widget order**, choose **Configure…** beside the
System Monitor you want to change. Under **Panel sections**, arrange CPU,
Memory, Storage, Hardware sensors, GPU, Virtual machines and Top Applications.

1. Drag a row by its handle, click the up or down arrow, or focus the handle
   and press the Up or Down key. Hold a dragged row near the top or bottom
   of the view to scroll.
2. Use **Show** to include a section in the panel. Hidden sections keep
   their position and preferences. You can hide every section and still use
   the readouts on the bar.
3. Select **Start expanded** for the sections you want open each time.
   Click a heading in the panel to expand or collapse it temporarily.
   Closing the panel clears these temporary choices.
4. Choose **Save** to apply the layout or **Cancel** to discard your edits.
   **Restore defaults** resets all settings for this widget when you save.

By default, Hardware sensors and Top Applications start collapsed. Virtual
machines is hidden. The other sections start expanded when available.
Collapsing Storage or Hardware sensors leaves active warnings visible.

To keep two layouts, choose **Duplicate** in **Widget order**. The copy
appears beside the original with the same settings. Configure and move
each independently. For example, put GPU first on one widget and start
the other with Top Applications expanded and sorted by memory.

When you have more than one System Monitor, choose **Remove…** and confirm
the position to delete just that widget and its settings. To hide all
copies and keep their settings, disable System Monitor in **Components**.

### Inspect individual CPUs

The CPU heading and tooltip show the temperature in °C and the highest
current CPU frequency reported by hyprhwmon. Each reading disappears if its
sensor is unavailable. Frequency is shown in MHz below 1 GHz.

Select **Logical CPUs** in the panel to expand the individual readings.
Each row corresponds to one logical CPU, so a processor with simultaneous
multithreading can have several rows per physical core. Use the arrows to
page through groups of six. Select **Logical CPUs** again to collapse them.
If the service has no individual readings, the panel keeps the CPU total
and omits this control.

### Inspect memory usage

Select **Memory details** below the RAM reading. Select it again to collapse
the section. The control is enabled by default. You can hide it in the
widget’s settings without changing the bar readout.

- **Available** estimates how much RAM applications can use without swapping.
  The widget calculates used RAM as total minus available. **Free** is
  completely unused RAM.
- **Cached** is the page cache, which includes shared memory and tmpfs.
  **Shared** reports that shared memory and tmpfs usage. **Buffers** are
  kernel block buffers. **Reclaimable** is the portion of kernel slab caches
  Linux can try to free. These figures overlap and should not be added up.
- **Swap** shows space used, total capacity and the percentage in use.
  **No swap configured** means the system reports zero capacity.
- **Memory pressure** measures time lost waiting for memory. **Some** means
  at least one task was stalled. **Full** means all active tasks were stalled
  at once. The percentages are Linux averages over 10 seconds, one minute
  and five minutes. High RAM usage can occur with very little pressure.

The widget omits unavailable readings. Older versions of hyprhwmon may
show less detail. See the [installation requirements](installation.md#requirements)
to check which readings your collector supports.

### Monitor storage

Open **System Monitor** and scroll to **Storage**. The panel shows the
selected drive’s raw capacity and current read and write speeds. Both graphs
use the same scale, with the peak across the last minute shown below them.
Open the panel to start sampling. Closing it clears the storage history.
A dash while the collector measures the first interval is normal.

Use the drive menu to inspect another drive for this visit. To save a choice,
open **Settings → Bar → Widget order → Configure…** beside System Monitor.
Enable **Show** for **Storage** under **Panel sections** and choose a **Storage drive**.

- **Automatic** follows the single drive backing `/` when known. Otherwise
  it uses **All drives**. These are the default selection rules.
- **All drives** combines whole-drive activity and lists the reported
  filesystems, including those with an unknown backing drive.
- A named drive filters activity and filesystems to that drive. The saved
  selection uses the Linux device name, such as `nvme0n1`. If it disappears,
  the widget waits for that name to return. Linux can reuse names after a
  restart or device replacement.

Expand **Mounted filesystems** for mount paths, filesystem types, used
space, capacity and space available to your user. Reserved blocks can make
available space smaller than total minus used. A filesystem spanning several
drives shows its full size and lists the backing drives. A drive without a
mounted filesystem can still have activity and a capacity reading.

**Storage** is visible by default. Turn off **Show** to hide it for this
widget. **Show panel graphs** controls the charts independently. Older collectors
may omit drive capacities and associations. Use **All drives** to inspect
unassigned filesystems.

### Check drive health

In **System Monitor → Storage**, expand **Drive health**. Use the drive
menu to inspect one drive or choose **All drives** for a separate report
per drive. Depending on what the drive reports, you can see its SMART
status, temperature, power-on hours, bad sectors or media errors. NVMe
drives can also show estimated endurance used and remaining. A drive
can exceed 100% of its rated endurance and still operate. Multiple NVMe
namespaces on the same controller can share one set of counters.

The panel checks the [cached report](installation.md#requirements) on
opening, when the drive list changes and about once a minute while open.
The update time refers to the drive reading. Reports at least an hour old
are marked **Last report** and cannot trigger a high temperature warning.
Missing or unsupported readings give no verdict.

In **Settings → Bar → Widget order**, choose **Configure…** beside
System Monitor. With **Storage** visible, each widget has three
controls.

- **Drive health** is on by default. Turn it off to stop requesting health
  reports while keeping storage activity and filesystem usage.
- **Health warnings** is on by default. The panel highlights SMART warnings,
  bad sectors, media errors, exhausted rated endurance and high temperatures
  for the selected drives even when details are collapsed. Closing the panel
  stops these checks. There are no background notifications.
- **High temperature warning** defaults to **70 °C**. Choose a threshold
  from 50 to 90 °C in 10 °C steps or **Off** to keep only other warnings.

### Monitor hardware sensors

Open **System Monitor → Hardware sensors** to see the temperatures and
fan speeds reported by your hardware. The list can include motherboard,
chipset and voltage regulator (VRM) temperatures, along with CPU, case
or pump speeds. A reading of **0 RPM** means the sensor reported zero.
Disabled, faulted and unreadable inputs are omitted.

With **Show panel graphs** enabled, select any reading for its last minute of
history, including the low and peak. Select it again to collapse the graph.
The widget checks sensors about every two seconds while the panel is open.
Closing the panel clears the history. A sensor that disappears starts a
fresh graph when it returns.

In **Settings → Bar → Widget order**, choose **Configure…** for System
Monitor. **Hardware sensors** is on by default. The two warning controls
start at **Off** because unused inputs can return unusual temperatures
and some fans stop when idle.

- **High sensor temperature** highlights readings at or above the chosen
  temperature. **Low fan speed** highlights speeds below the chosen RPM.
  Choose **Stopped only** to highlight zero RPM.
- Under **Individual sensors**, choose a channel and enter a **Display name**,
  turn off **Show in panel** to hide it or turn off **Sensor warnings** for
  that channel alone. **Reset sensor** removes the selected channel’s changes.
- Select **Save** to apply the changes. Warnings appear in the panel,
  including when the sensor list is collapsed. They never change fan speeds.

Driver labels such as `fan2` do not identify what is plugged into a header.
Use your board documentation to match them. Repeated labels show a short
identifier. Saved names follow the device location and channel across
Linux sensor renumbering. A hardware change can create a new entry or reuse
an existing location. Channels without a unique identity are display-only.
See [sensor requirements](installation.md#requirements) for missing readings.

### Monitor top applications

Open **System Monitor** and expand **Top Applications** to see the five
busiest applications by CPU usage. Choose **Memory** to rank them by RAM or
**CPU** to switch back. Collapsing the list restores the saved sort order.
The panel samples about every two seconds while the list is open. CPU shows
**—** until two samples are available. A single busy core on a machine with
eight logical CPUs accounts for about 12.5% of total CPU capacity.

Each row groups open windows across workspaces by application identity.
The process count includes measurable child processes under your account.
A process that owns multiple windows counts once. Detached helpers and
background services without windows may be missing. Memory sums each
process’s [resident memory](https://docs.kernel.org/filesystems/proc.html).
Shared pages can count toward more than one process, so adding the rows
together can overstate actual RAM use.

Choose **Close** and check the application name and window count before
confirming. Hyprland asks those windows to close. The app may ask you to
save changes or keep running in the tray. If the window group changes or
the shell cannot verify its identity, cancel and select the app again.

Under **Settings → Bar → Widget order → Configure…** beside System Monitor,
use **Show** beside **Top Applications** to show or hide this section. **Sort applications
by** sets the starting order. **Applications shown** offers 3, 5, 10 or
15 rows. Each widget keeps its own preferences.

### Choose a graphics card

**GPU** is enabled by default under **Panel sections**. The panel shows utilization, temperature,
power in watts and dedicated video memory when available. **Show panel graphs**
also controls the GPU history. The bar keeps its existing CPU and memory
layout until you select **GPU only** or **CPU, memory and GPU**.

Use **Graphics device** to save a card for this widget. **Automatic** uses
the first card reported by hyprhwmon. Identical cards are distinguished by
their PCI addresses. The picker in the panel lets you inspect another card
until you close the panel. If a saved card is disconnected, the widget keeps
its address and waits for it to return. Histories stay separate for each GPU.

For Intel GPUs, **Busiest engine class · visible clients** measures work
attributed to applications hyprhwmon can observe under your account. Other
users’ work or short-lived applications may be absent. A GPU can be awake
with no engine activity. A dash means the driver has not supplied enough
data to measure utilization. A measured idle interval reads 0%.

An integrated GPU may use system memory exclusively. In that case there is
no dedicated VRAM row. Some drivers report only the capacity. If Intel
utilization or VRAM is missing, check the [monitoring service](installation.md).

### See how much CPU a virtual machine uses

Enable **Virtual machines** in the widget’s configuration and open the
panel. This requires a hyprhwmon daemon with the optional `vms` capability.
HyprShelld requests VM details only while that panel is open.

The bar and main graph keep showing the whole computer. The additional
section estimates the host share excluding the listed VMs and shows each
VM’s share of total CPU capacity, including emulator overhead. Where
available, a second percentage measures how busy its virtual CPU threads
are relative to their own capacity. Those threads already count toward
the total.

For example, two vCPUs on a four-CPU machine can be idle. If both spend
half the interval running, they use about 25% of the whole machine before
emulator overhead. The RAM figure is what the host charges to the VM,
including overhead. The guest’s own memory meter may differ.

Hyprhwmon recognizes readable libvirt/QEMU scopes in the cgroup v2
`machine.slice` hierarchy. Other workloads remain in the host estimate.
A dash means the counters are unavailable or still warming up. The host
cannot infer utilization of a fully passed-through GPU from these counters.

## Control media playback

Start a song or video in an app that supports MPRIS, the Linux desktop media
interface. On the default bar, **Media Player** appears after Workspaces.
Select it to see the track, artist, album and player. Use the buttons to
pause, resume or change tracks. Drag the position slider or focus it and use
the arrow keys to seek. Controls depend on the app. A live stream without a
known duration has no position slider.

**Automatic** follows a playing app, then a paused one. To control a specific
app while several are open, select it in the player menu. Select
**Automatic** to switch back. If the chosen app closes, the widget returns
to automatic selection. The choice is shared across displays until you lock
the session or restart the bar service.

The [media keys](keyboard-shortcuts.md#use-the-media-keys) control the same
player, even in fullscreen or with the widget disabled. An unsupported
command leaves other players alone.

### Customize Media Player

Open **Settings → Bar → Widget order** and choose **Configure…** beside
**Media Player**. If it is missing, enable it in **Settings → Components →
Bar Widgets**. Use **Add to Bar** if the widget has no placement.

- **Bar display** offers an icon, the track title, or the artist and title.
  Side bars keep the icon or artwork upright. Hover for the track details.
- **Maximum width** limits the text and icon together to 100–400 pixels
  on horizontal bars. The default is 220 pixels.
- **Show artwork** uses local or embedded covers from the player. A music
  note appears when the cover is missing, unsupported or available only
  from a website. The shell does not download covers.
- **Hide when inactive** is on by default. Paused tracks stay visible.
  Turn it off to keep the player button available when playback stops.

Settings uses a sample track for the preview. Choose **Save** to apply your
preferences. To undo customizations, choose **Restore defaults**, then **Save**.

## Open the Power menu

Select the power icon on the bar or connected frame to lock, suspend, hibernate,
log out, restart or shut down. **Hibernate** appears on systems that support it.
A temporarily blocked action shows its reason. Choose **Power
settings** to change which actions appear or whether they require confirmation.

When your machine reports a system battery or UPS, the Power icon becomes a
battery gauge. Hover over it for a quick reading, or open the Power menu to
see the charge percentage and charging state alongside the session controls.
While charging, the menu shows the estimated time until full. While discharging,
it shows the estimated time remaining. The estimate appears when UPower supplies
one. On a laptop with multiple batteries, the gauge shows their combined charge.
On a desktop with only battery-powered accessories, the usual Power icon opens
the same menu. You can receive low and critical battery notifications with the
Power menu closed or the widget disabled. Change that preference in
**Settings → System → Power**.

On laptops with a controllable backlight, use **Display brightness** to dim or
brighten the built-in screen. The slider follows changes made with the laptop’s
brightness keys or in **Settings → Displays & sound → Displays**.

Under **Power profile**, select a mode to change how the whole computer balances
power use and performance. The menu lists the modes your system offers and
follows changes made in Settings or another power tool.
[Power preferences](settings.md#choose-what-appears-in-the-power-menu)

## Switch Bluetooth adapters

Click the Bluetooth icon to see which adapter the bar is showing. Open
**Adapter** to choose another radio, or use **Adapter power** to turn the
selected radio on or off. Under **Paired devices**, choose **Connect** or
**Disconnect** beside a device. Switching adapters shows the devices paired
with that radio.

When available, the device’s battery percentage appears next to its connection
state. Choose **⋯** beside a paired device to change its trust, block or
unblock it, rename it or forget its pairing on this adapter. Devices marked
**Blocked** stay in the list so you can unblock them here.
[Manage a paired device](settings.md#manage-a-paired-device)

Choose **Make discoverable** to let nearby devices find this computer
for the time shown. The countdown continues when you close the widget.
Choose **Stop** in the widget or Settings to hide the adapter early.
To change the name other devices see, open **Bluetooth settings**.
[Visibility and Bluetooth name](settings.md#make-this-computer-discoverable)

Choose **Pair a new device** to scan for nearby accessories. Choose **Pair**
beside your device and follow the prompt in the widget. The scan stops
automatically after 30 seconds. Keep the widget open while pairing.
[Pairing and passkey instructions](settings.md#pair-a-new-device)

**Bluetooth settings** opens the same controls in Settings.
On a customized bar, open **Settings → Components → Bar Widgets**
and enable **Bluetooth**. If it has no placement yet, choose **Add to Bar**.
You can use Bluetooth Settings even when the widget is disabled.
[Choose a Bluetooth adapter](settings.md#choose-a-bluetooth-adapter)

### Show connected devices or battery percentages

Open **Settings → Bar → Widget order** and choose **Configure…** beside
Bluetooth. **Bar display** controls what you see for the selected adapter.

- **Icon only** is the default.
- **Connected device count** shows how many devices are connected, including
  zero when the adapter is on and nothing is connected.
- **Battery percentages** shows up to three reported levels, lowest first.
  Hover to match the readings to devices. If no connected device reports a
  level, the bar shows the icon alone. A reported 0% is still shown.

Choose **Side by side** or **Stacked**, put the icon or value first and
choose which part to emphasize. **Stack alignment** places the icon and
values at the left, center or right of the widget. Narrow side bars stack
the items automatically and keep the text upright.

The preview uses sample devices. Choose **Save** to apply the layout to
that widget. **Bluetooth settings** opens the adapter and device controls.

## Check the active network connection

Select **Network** on the bar or connected frame to see the active connection
and its interface. The widget follows the network services already running on
your desktop.

- With **NetworkManager**, the icon follows the primary connection. An active
  local-only Wi-Fi or Ethernet link can still appear when there is no default
  route. The Wi-Fi panel shows signal strength when the access point reports it.
- With **iwd and systemd-networkd**, the widget uses the interface state from
  networkd and the connected Wi-Fi name when your session can read iwd. If
  several links are up, it favors a routable interface over one with only
  local connectivity. It can also show Ethernet with networkd alone or Wi-Fi
  with iwd alone. The iwd panel
  omits signal percentage because the station does not publish it passively.

**Disconnected** means the service reports no active link to display.
**Network status unavailable** means the widget cannot read a supported
provider.

On a fresh installation, Network sits between the system tray and speaker.
An upgrade adds it automatically to the stock layout. On a customized main
bar, enable it under **Settings → Components → Bar Widgets** and use
**Settings → Bar → Widget order** to choose its position.

## Join or switch Wi-Fi networks

Open **Network** on the bar or frame, or go straight to **Settings → Network**.
Both show the nearby networks for the selected Wi-Fi adapter. You can use the
Settings page even when the widget is disabled.

1. Choose an adapter if more than one is available. Select **Scan** to refresh
   the list.
2. Select a nearby network. Open and saved networks connect directly. For a
   new password-protected personal network, enter its password and choose
   **Connect**. The network service manages the saved credentials.
3. To switch, select another network. To disconnect, select the row marked
   **Connected · Disconnect**. Both views follow the connection change.

For enterprise Wi-Fi, select the network, choose **PEAP · MSCHAPv2** or **TTLS · PAP**, and enter the exact authentication server name and CA certificate supplied by your administrator. NetworkManager saves a user-scoped profile after a successful connection. Standalone iwd saves the server trust for the computer and requests your account credentials when needed. To change a saved trust configuration, forget the profile in Settings and enroll again. An administrator can provision other supported enterprise methods in advance.

A network that requires a browser login can offer **Sign in to network**. Select it to open your browser. NetworkManager supplies its configured connectivity-check address when the active link reports a captive portal. On a standalone networkd link, HyprShelld first checks the network's advertised HTTPS portal API. You enter any credentials in the browser.

If a password is rejected, select the network again to retry. Press **Escape**
to dismiss password entry or use **Cancel** during an outstanding join.
An association can succeed while the adapter is still obtaining an IP address.
If access is denied, check that the desktop session can control the adapter
through NetworkManager or standalone iwd.

The Wi-Fi power switch is available here and in **Settings → Network**.
NetworkManager has one switch for all its Wi-Fi radios. Standalone iwd shows
each radio separately. If a hardware switch blocks Wi-Fi, turn it back on at
the device. Under **Ethernet**, choose the interface you want to connect or
disconnect. Its state helps distinguish a missing cable from a usable link.

For a network that does not broadcast its name, choose **Join hidden network…**
and enter its exact name, including spaces. With NetworkManager, select
**Personal** or **Open**. For a previously saved personal profile, you can
leave the password blank to reuse its stored credential. For a first-time
hidden connection, standalone iwd detects the security type. It can join an
open network with that name. A supplied password is used only for a protected
match on the chosen adapter.

To change auto-connect or remove a profile, open
[Saved Wi-Fi networks in Settings](settings.md#manage-saved-wi-fi-networks).

## Adjust volume and choose an output

The **Audio** speaker appears beside Network on a
new or unchanged default bar. If you customized your layout, enable **Audio**
under **Settings → Components → Bar Widgets**. Move it under
**Settings → Bar → Widget order**. The preview uses a sample level.

- **Scroll over the speaker** to adjust the default output. Each wheel
  notch changes the level by five percentage points.
- **Middle-click** to mute or unmute without changing the level.
- **Click** to open the volume slider and output list. The speaker beside
  the slider also toggles mute. You can adjust the level while muted.

Choose an output such as speakers or headphones. With the panel open,
press **Tab** to reach the output list, use the arrow keys to move and
press **Enter** to select. The selected mark follows the audio server's
confirmed default, including changes made in other mixers.
Each output keeps its own level. Changing the default may leave individual
apps on a device they explicitly selected. If a switch fails, **Retry**
refreshes the list so you can choose an available output again.

The slider follows the output’s maximum, initially 100%. Set a different limit or
rename and hide devices in [Audio settings](settings.md#customize-audio-devices).
Levels above 100% appear in the warning color. Press **Escape** or return to an application to close
the panel. Hiding the widget keeps [volume shortcuts](keyboard-shortcuts.md)
available. If no output appears, [check the audio service](troubleshooting.md#volume-keys-or-the-volume-indicator-do-nothing).

### Adjust an application's volume

Click the speaker, then **Applications**. Each active playback application
has its own volume slider and mute button. For example, you can mute a
browser while music continues at its current level. **Outputs** takes you
back to the device list. The slider above the application list still
controls the default output. In the application list, use the up and down
arrow keys to choose a row. Space toggles mute. Enter focuses its slider
so the left and right arrow keys can adjust the level.

Streams with the same application ID share one row. If an application
omits its ID, streams from the same sound-server client share a row.
The slider shows the loudest channel in the group and preserves the
relative levels as you adjust it. A group shows **Muted** when all its
streams are muted. Rows disappear when their last playback stream ends.

### Show a number beside the speaker or microphone

In **Settings → Bar → Widget order**, choose **Configure…** beside the
Audio or Microphone instance you want to change. Each starts with an icon.
Turn on **Show level** to add a number. Choose **Side by side** or **Stacked**,
place either part first, and choose equal emphasis, a larger icon or a larger
value. The preview follows your choices before you save. On a narrow side
bar the pair stacks when it needs more room, keeping the selected order.
Use **Stack alignment** to align the icon and value with the left edge,
center or right edge of that widget. Each instance remembers its choice.

**Percentage** shows the same level as the slider. **Decibels** shows the
gain setting of the loudest channel. Normal gain (100%) is 0 dB, 50% is
about −18.1 dB and zero gain is −∞ dB. Muting preserves the gain and changes
the icon. An unavailable device shows a dash. Devices without a decibel
scale show a percentage while the preference remains saved.
[PulseAudio volume reference](https://www.freedesktop.org/software/pulseaudio/doxygen/volume.html)

## Adjust microphone gain and choose an input

The **Microphone** widget has its own position in **Settings → Bar → Widget order**.
On a new or unchanged bar it sits between Audio and Notifications. On a customized
bar, enable it under **Settings → Components → Bar Widgets**. Either widget can
be used on its own.

- **Middle-click the microphone** to mute or unmute the default input. A slash means
  it is muted. Hover over the icon to read the mute state and gain.
- **Scroll** to adjust input gain in five-point steps, or **click** to open the
  gain slider. Adjusting gain leaves a muted microphone muted.
- **Choose an input** from the panel. If the current microphone is muted, the
  shell mutes the selected input before switching to it. With the microphone
  unmuted, switching preserves the destination's own mute setting.

The icon shows the selected device's mute state. HyprShelld reads device
settings without opening a recording stream. The list includes hardware and
virtual microphones and omits output monitors.

## Use the system tray

Apps that publish a status icon appear together in the tray. With no icons, the
tray takes up no space. The tray starts enabled on new and unchanged default
bars. If you customized your bar before upgrading, enable **System Tray**
under **Settings → Components → Bar Widgets**, then choose its position in
**Settings → Bar → Widget order**. The preview shows sample icons.

Hover over an icon for details. A dot means the app needs attention. Click
to use the app's primary action or right-click to open its menu. Some apps
open a menu on either click. An app that provides its own context menu
controls how that menu opens and closes.

Click the chevron to see extra icons in a single scrollable row or column.
While a shell menu has keyboard focus, use the arrow keys to move between
actions and submenus, Enter to select and Escape to dismiss. The back button
returns to the extra icons. The shell closes the panel when you lock your
session.

### Organize tray icons

Drag an icon along the bar or within the popout to change its position.
**Hold the right mouse button** on an icon to organize it, even if the app
opens its own menu. Shell menus also offer **Organize icon…**.

- **Hide in overflow** moves an icon behind the chevron. Its app keeps running.
- **Show on bar** makes it eligible for its saved position again. If that
  position is past the visible limit, use **Show first** to bring it to the front.
- **Move earlier** and **Move later** change the order without dragging.
  With an icon focused in the popout, use Ctrl and the arrow keys along the
  row or column. Shift + Menu opens the same organizer.

All displays share the order and hidden list. The shell remembers app IDs
across restarts. Icons that share an ID move and hide together, but clicking
an icon still acts on that particular instance. If an app closes during a
drag or another display saves a new order, start the drag again.

### Customize the system tray

Open **Settings → Bar → System Tray** or choose **Configure** for System Tray
in **Widget order**. The preview uses sample apps.

- **Visible icons** defaults to **Auto**, which shows up to 10 icons when
  space allows. Choose a limit from 1 to 20. **Icon spacing** ranges from
  0 to 20 pixels and starts at 8.
- **Show extra icons** defaults to **In a popout**. Choose **On the bar**
  to expand in place. Scroll to see more icons, then click the chevron to
  collapse. A narrow bar that only fits the chevron still opens a popout.
- **Icon color** starts at **Original**. Choose **Monochrome** or use the
  theme's **Primary** or **Secondary** color and adjust **Tint strength**.
- Under **Hidden apps**, choose **Restore** even if the app is closed.
  **Reset system tray** restores the default appearance and preserves widget
  placement. If you have a saved order or hidden apps, it asks before
  clearing those lists.

Disabling the widget removes it from the bar and leaves the apps running.

## Read active notifications

Click the bell on a display with a bar to open the center there. A dot on the bell
means at least one notification is active. New arrivals appear first. When an
application updates a notification, its text changes in place. Use the × on
an item to dismiss it, or press Escape to close the center and keep the item.
Expired notifications and notifications closed by the sending application leave
the list automatically.

On a standalone bar, the center opens from the bell and detaches. If a dock
on that display appears beside the open center, the panel makes room for the
dock. Dismissing the center closes the gap before the panel shrinks back to
the same bell. In a connected
frame, the bell’s region determines where the panel joins and retracts. In
**Center**, it joins the bar edge. In **Start** or **End**, it also joins the
adjacent frame edge. On a side bar, Start is at the top and End is at the
bottom. A new banner at the same corner sits against the open panel.
When the focused display uses the standalone layout,
incoming notifications appear in the center without opening a banner on another
display. Moving the frame to another monitor withdraws its visible banner.

Emaild alerts can offer **Open**, **Mark read** and **Archive** in the center
and on connected-frame banners. Group labels indicate when an action applies
to all messages in that alert. Press the arrow keys in the center to choose an
item, then Tab to its actions and Enter to activate one. Press Delete or click
× to dismiss the alert without changing the messages. On very narrow banners,
use the center for actions. Actions are unavailable on the lock screen and
in history. Emaild alerts never enter session history.

HyprShelld starts its own notification service on demand as
`org.hyprshelld.Notifications1` and leaves the desktop notification provider
in place. For a dedicated D-Bus broker, set `HYPRSHELLD_NOTIFICATION_BUS_ADDRESS`
for the shell and use the same address with the notification service’s
`--bus-address` option. The center shows **Notifications unavailable** until the
provider connects. A connected provider with an empty list shows
**No active notifications**.

Locking closes the desktop center and withdraws the bar and frame notification
indicators. The lock screen hides notification details by default. Open the
bell and select **Privacy**, or choose **Lock screen privacy…** in
**Settings → Desktop & panels → Notifications**. Both links open the same
switch in **Lock & Login**. Open the bell after unlocking to read active
notifications. [Hyprlock notification privacy](lock-login.md#notification-privacy-with-hyprlock)

## Keep expired notifications for this session

Open **Settings → Desktop & panels → Notifications** and enable
**Session history**. This option starts off. Click the bell, then **History**,
to read the latest 50 eligible
notifications in order of expiry, newest first. Choose **Active** to return to
items that are still open.

A notification must arrive or be updated while history is enabled, then
expire naturally. The service skips items marked transient by their sender
and items dismissed by you or closed by their application. A replacement
uses the latest text and transient flag.

**Clear** empties history and preserves active notifications. Turning off
**Session history** also empties it. The preference is saved. Notification
text is held in memory and disappears when the notification service stops.

## Choose when the bar attaches

Under **Settings → Bar → Placement**, select how the bar sits along its
chosen edge. The choice saves automatically and applies to every bar.

- **Automatic** uses the saved floating spacing. When a maximized window
  covers the current workspace, the bar on that display attaches to the edge.
- **Always attached** spans the chosen edge on each selected display, including
  empty workspaces. On an ordinary workspace, the two corners against the
  screen edge are square and the two facing the workspace follow the shared radius.

Use **Reset** in Placement to return to **Automatic**. Your saved spacing is
used again when the bar floats. Existing installations start in **Automatic**.

## Change the bar height

1. Open **Settings → Bar → Size**.
2. Drag **Bar height**, checking the pinned preview as you adjust it.
3. Release the slider to save and update every bar.

For keyboard adjustment, Tab to the slider and use the arrow keys. Keyboard
changes save as you adjust the value. The range is **24–96 logical pixels**;
the default is **40**. Select **Reset** in Size to restore it.

Height describes the content body. A visible border adds its own space above
and below it: a 40-pixel bar with a 5-pixel border is 50 pixels tall overall.
The border does not eat into widget padding. On a short or narrow bar, the
rendered corner radius is limited to keep the shape valid.

## Customize shared spacing

1. Open the **Spacing** card.
2. Set **Inner spacing**, the gap between the floating bar and windows.
3. Set **Outer spacing**, the clearance at the top and sides of the display.
4. Choose whether **Sync Hyprland window spacing** should also control the
   corresponding managed window gaps.

Both values accept **0–32 logical pixels**. Each interaction saves both values
and the synchronization choice together. **Reset** restores inner spacing
**8**, outer spacing **12**, and synchronization **on**.

The floating bar reserves its complete height and vertical spacing so tiled
windows do not sit underneath it. With window-spacing synchronization enabled,
the inner value also supplies the gaps between windows. The outer value
supplies the right, bottom, and left window gaps; the top window gap is zero
because the bar's reservation already provides that space.

Synchronization needs a usable [managed Hyprland baseline](getting-started.md#before-managing-hyprland).
With that baseline, saved shared values can apply automatically through a
configuration reload; changes that need the next sign-in remain staged. Without
it, the bar still changes, but the matching window settings wait for explicit
Apply or compositor takeover. The window-gap controls under **Appearance** are
read-only while shared spacing controls them.

Turn synchronization off to give Hyprland separate window gaps without changing
the bar. Upgrades from settings that predate shared spacing keep synchronization
off, preserving prior window gaps until you opt in.

### When a window is maximized

A maximized window keeps the bar visible from end to end on its selected edge, with all four bar corners square. The bar releases its floating margins and reserves its thickness. In a connected frame, **Inner corner radius** still shapes the desktop opening. The dock attaches to its own edge with the app icons centered. An auto-hidden dock appears when you move to the edge. The window shrinks to make room while the dock is visible and grows back when it hides.

Attachment follows the visible workspace on each display. Restoring the window returns that display to its saved placement and visibility settings. Hyprland's own window gaps still apply. In true fullscreen, the bar and dock yield the display, including their edge-reveal targets.

## Customize the shared border

Open **Bar → Shared shell border**:

- **Show border** hides or shows the shared line without forgetting its width
  or radius.
- **Border width** accepts **0–20 logical pixels**, default **1**. The line
  wraps the content body on the bar and both Searchd modes; increasing it keeps
  their internal padding intact.
- **Corner radius** accepts **0–20 logical pixels**, default **15**. It shapes
  the bar and synchronized window corners. Searchd keeps its own panel shape.
- **Sync Hyprland window borders** shares width and radius with managed
  Hyprland windows. It does not synchronize window-border colors.

Each change saves the complete shared-border choice. **Reset** enables the
line, restores width **1** and radius **15**, and turns window synchronization
on. With synchronization enabled, hiding the line also sets the managed window
border width to zero; the saved shell width and radius are retained.

Window synchronization has the same managed-baseline requirement as spacing.
Use **Appearance → Override window borders** if windows should have their own
geometry. Other window effects, such as blur and shadows, stay independent.

### Change the border color

The shell border uses the current palette's **Outline** color:

1. Open [Appearance → Colors](colors.md).
2. In **Color roles**, select **Light palette** or **Dark palette**.
3. Under **Text and outlines**, select the **Outline** swatch.
4. Choose a color, select **Use color**, then **Save colors**.

The bar and both Searchd modes use the same result; they do not have separate
border-color pickers. An Outline override also affects other controls that use
that palette role. It does not recolor Hyprland window borders or the artwork
in your wallpaper.

## Switch workspaces

Select an inactive workspace circle to switch to it. The current workspace is
a filled circle; other workspaces use smaller hollow circles. Numbers appear
inside numbered workspaces and initials inside named ones by default. A
separate attention marker identifies a workspace needing attention.

The switcher shows existing workspaces assigned to that display: numbered
workspaces in numeric order, then named workspaces alphabetically. Persistent
empty workspaces are included; special workspaces and invented empty places
are not. Workspaces appear, disappear, or move as Hyprland's state changes.

On Hyprland 0.57, renaming a workspace updates its label while the bar
continues to open the same workspace. Application icons for pinned windows
stay on the display where the windows appear.

To create persistent workspaces or change switching rules rather than their
bar presentation, use [Workspaces settings](workspaces.md).

## Customize the workspace switcher

Open **Settings → Bar → Workspaces**. Each interaction saves for every bar.

| Control | What it changes | Default |
| --- | --- | --- |
| Show workspace identifiers | Numbers or named-workspace initials inside circles | On |
| Show workspace names | Full custom/named workspace labels beside circles; ordinary numeric labels are not repeated | Off |
| Show application icons | Applications open on each workspace | Off |
| Maximum icons | One to five icons per workspace, followed by a `+N` overflow summary | 3 |
| Show occupied only | Hide empty workspaces, including persistent ones, while keeping the current workspace visible | Off |
| Scroll to switch | Off, normal, or reversed scrolling over the switcher | Off |

Identifiers and names are independent: show either, both, or neither without
losing the filled-current/hollow-inactive distinction. Older Numbers, Compact,
or Names preferences convert to equivalent switches without changing the
other preferences.

With application icons enabled, the current workspace represents windows
individually and emphasizes the active one. Select an icon there to bring that
window forward. On an inactive workspace, repeated applications are grouped
with a count; selecting any icon switches to that workspace instead of targeting
a hidden window.

Scrolling moves among the real workspaces currently shown on the display.
It stops at either end and does not wrap around. **Maximum icons** is available
when application icons are shown.

The Workspaces card's **Reset** restores all defaults in the table immediately.
While saving, only this card is briefly unavailable; the core Bar cards remain
independent. Disabling Workspace Switcher in Components dims this card without
forgetting its values. Re-enable the component to edit it again.

## Component failure notices

If a component cannot restart automatically, one bar temporarily replaces its
widgets with a failure notice, for up to six seconds or until recovery. The **!**
badge then remains on every bar while the failure persists. On a narrow side
bar, the notice uses a shorter service-error message. On a very short bar it
temporarily hides some labels to make room. The full failure message remains
available to accessibility tools.

Open Settings to see which component is affected. If the shell health service
is available, **Restart** requests recovery; the warning clears only after
recovery is confirmed. If the bar itself is down, open **Desktop services** in
Settings to check or restart **Bar**. Its restart restores the bars across
displays. An open launcher keeps its search while it holds keyboard focus.
If Hyprland transfers input to another window, the launcher closes.

## Troubleshooting

- **The switcher is missing or dimmed.** Check **Components → Bar Widgets**.
  If enabled, read the workspace connection or configuration warning. A lost
  workspace connection makes the switcher inactive until it returns.
- **Only Workspaces is read-only.** Its component catalog, preferences, or
  placement may be unavailable. Height, spacing, and borders can still work.
- **Size, spacing, and borders are unavailable.** Core settings are disconnected
  or busy. Displayed values may be stale. Wait for reconnection and check
  [service status](managing.md#check-status) if the warning persists.
- **A height save failed.** The warning appears in the scrolling settings area;
  the last successfully saved height stays in use. Unrelated workspace choices
  are not blocked by that failure.
- **The bar changed but window gaps or borders did not.** Check synchronization
  and managed Hyprland status. Do not take over an existing configuration merely
  to dismiss a warning; read the [takeover consequences](getting-started.md#before-managing-hyprland)
  first.

For restored/defaulted or newer-format settings warnings, see
[Settings basics](settings.md) and [Troubleshooting](troubleshooting.md).
