# System Monitor on the bar

[User guide](../index.md) · [Bar](../bar.md)

## Monitor CPU and memory

Add **System Monitor** under **Settings → Apps & accounts → Components → Bar Widgets**. It needs the optional [hyprhwmon service](../installation.md).
The default view shows CPU and memory percentages. Click the widget to see
both readings, used and total memory in GiB, and the last minute of activity.
The graphs use the same 0–100% scale. The newest reading is on the right.

Open **Settings → Desktop & panels → Widgets → Configure…** beside System Monitor.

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

The preview uses sample values. A dash means no reading yet. If the service stops, the panel explains what is missing and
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

In **Settings → Desktop & panels → Widgets**, choose **Configure…** beside the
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

## Read more sensors

- [Memory, storage and drive health](storage.md)
- [Fans, temperatures and top applications](activity.md)
- [Graphics cards and virtual machines](gpu.md)
