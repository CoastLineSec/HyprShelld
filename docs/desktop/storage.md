# Memory, storage and drive health

[User guide](../index.md) · [Bar](../bar.md)

Open [System Monitor](monitor.md) on the bar. Expand the section you want to inspect. Choose visible sections separately for each copy.

## Inspect memory usage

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
show less detail. See the [installation requirements](../installation.md#requirements)
to check which readings your collector supports.

## Monitor storage

Open **System Monitor** and scroll to **Storage**. The panel shows the
selected drive’s raw capacity and current read and write speeds. Both graphs
use the same scale, with the peak across the last minute shown below them.
Open the panel to start sampling. Closing it clears the storage history.
A dash while the collector measures the first interval is normal.

Use the drive menu to inspect another drive for this visit. To save a choice,
open **Settings → Desktop & panels → Widgets → Configure…** beside System Monitor.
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

## Check drive health

In **System Monitor → Storage**, expand **Drive health**. Use the drive
menu to inspect one drive or choose **All drives** for a separate report
per drive. Depending on what the drive reports, you can see its SMART
status, temperature, power-on hours, bad sectors or media errors. NVMe
drives can also show estimated endurance used and remaining. A drive
can exceed 100% of its rated endurance and still operate. Multiple NVMe
namespaces on the same controller can share one set of counters.

The panel checks the [cached report](../installation.md#requirements) on
opening, when the drive list changes and about once a minute while open.
The update time refers to the drive reading. Reports at least an hour old
are marked **Last report** and cannot trigger a high temperature warning.
Missing or unsupported readings give no verdict.

In **Settings → Desktop & panels → Widgets**, choose **Configure…** beside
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
