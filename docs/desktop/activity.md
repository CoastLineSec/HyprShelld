# Hardware sensors and top applications

[User guide](../index.md) · [Bar](../bar.md)

Open [System Monitor](monitor.md) on the bar. Use **Settings → Desktop & panels → Widgets → Configure…** to choose which details to show.

## Monitor hardware sensors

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

In **Settings → Desktop & panels → Widgets**, choose **Configure…** for System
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
See [sensor requirements](../installation.md#requirements) for missing readings.

## Monitor top applications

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

Under **Settings → Desktop & panels → Widgets → Configure…** beside System Monitor,
use **Show** beside **Top Applications** to show or hide this section. **Sort applications
by** sets the starting order. **Applications shown** offers 3, 5, 10 or
15 rows. Each widget keeps its own preferences.
