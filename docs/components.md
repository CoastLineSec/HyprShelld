# Components

[User guide](index.md) · [Settings basics](settings.md)

Use **Settings → Components** to enable built-in features and manage local
third-party packages. The page groups them into **Bar Widgets**, **Desktop
Widgets**, **Services**, and **Shell Applications**.

## Enable a built-in feature

Find the feature and use its enable switch. Built-in components cannot be
removed. Disabling one keeps its preferences and placement so you can restore
it later.

Feature preferences stay on their normal pages. For example, the **Workspace
Switcher** is enabled here, but its labels, icons, and scrolling behavior live
under **Bar → Workspaces**. When the component is off, that card remains
visible with its values, but its controls and Reset are unavailable.

Enable **Date & Time** in **Bar Widgets**. Choose its face, layout, date format and click action in
**Settings → Bar → Widget order → Configure**. In **Widget order**, you can
also separate the two parts and move or hide either one. The hour format, region and
**Show seconds** live in **Settings → Time** and also apply to lock and login
clocks. [Date & Time widget](time.md#customize-the-date--time-widget)

Enable **System Tray** in **Bar Widgets** to show status icons from running
apps. Move the widget in **Settings → Bar → Widget order**. Choose
**Configure** there to change icon spacing, color and overflow, or to
restore hidden apps. See
[Use the system tray](bar.md#use-the-system-tray).

Enable **Network** in **Bar Widgets** to see the active connection and Wi-Fi
signal. From the bar or connected frame you can control Wi-Fi power, join a
nearby or hidden network, or connect and disconnect Ethernet. **Settings →
Network** also works with the widget disabled.
[Join or switch Wi-Fi networks](bar.md#join-or-switch-wi-fi-networks).

Enable **Audio** in **Bar Widgets** to show the speaker, volume slider and
default output picker. Disabling the widget keeps the Audio service running.
[Adjust volume and choose an output](bar.md#adjust-volume-and-choose-an-output).

Enable **Microphone** for input gain, mute and the default microphone picker.
Its placement and visibility are independent of Audio. Both use the Audio service.
[Adjust microphone gain and choose an input](bar.md#adjust-microphone-gain-and-choose-an-input).

Enable **Notifications** in **Bar Widgets** to show the bell in its saved
position. Click the bell to read and dismiss active items from the configured
notification provider. See the [bar guide](bar.md#read-active-notifications).

Add [Scratch Pad](bar.md#jot-down-a-note) in **Bar Widgets** to keep a single
local note across displays. Enable **Notepadd** in **Shell Applications**
to open the note in the editor or save it to a file.

[Files](files.md) opens on demand from the launcher. Under **Shell
Applications**, turn **Files** on or off without changing the default file
manager or your documents. Finish or cancel active transfers before disabling
Files. Closing the window lets accepted transfers continue in the background.

[Clock](clock.md) keeps alarms, timers, the stopwatch and focus sessions running when you close the window. Enable Clock under Shell Applications to restore its bar shortcuts and alerts.

[Calculator](calculator.md) opens on demand. Turn it on or off under Shell Applications.

[Weather](weather.md) shares a forecast between the application and bar widgets. Enable Weather under Shell Applications and choose **Weather settings…** to select a place.

[Notepadd](notepadd.md) opens text documents on demand. Save or discard
changes and close any open dialogs before disabling it. Your files and
preferred text editor stay unchanged. Other applications may still list
Notepadd in their **Open With** menus while it is disabled.

**Calendard** appears under **Shell Applications**. Enabled means available to
launch, not started automatically. Its preferences live inside the
[Calendard application](calendard.md). Save or discard an open draft before
disabling it; your saved events, accounts and preferences are retained.

**Emaild** is also a Shell Application, with an independent background engine.
Enabling the component makes the application available; it does not grant
access to a connected mailbox. Grant each account separately in **Settings →
Online Accounts**. If you [schedule inbox checks](emaild.md#schedule-inbox-checks),
the engine can start at sign-in with the window closed. Disabling Emaild
stops automatic checks, checkpoints local stores and retains profiles,
drafts, queued work and preferences. Re-enabling it resumes saved schedules
for authorized accounts.

## Add a plugin folder

1. Open **Settings → Components → Plugin folders** and select **Refresh**.
   The first refresh creates your inbox and displays its path. By default it
   is `~/.local/share/hyprshelld/plugins/`. If you set `XDG_DATA_HOME`,
   the inbox is `hyprshelld/plugins/` under that directory.
2. Place the plugin's folder directly inside the inbox. Its `manifest.json`
   belongs at the root of that folder. Select **Refresh** again. Discovery
   checks the files and lists the candidate with its status. It runs no code
   from the folder.
3. Select **Review…** on the folder. Check its identity, requested capabilities
   and content digest, then select **Install component**. Installation copies
   the inspected files into managed storage. Edits in the inbox take effect
   only after you review and install an update.
4. For a supported text widget, select **Add to Bar** on its installed card.
   The widget appears in the main bar. Use **Bar → Widget order** to move it.

An ordinary folder and a local archive use the same package checks. A folder
may omit `integrity.json`. HyprShelld then computes the file digests in its
private snapshot and leaves the source folder untouched. If the folder includes
`integrity.json`, the file digests must match it. Linked files and directories
are refused. Folders declaring the same component ID must be resolved before
review. A change to an installed package's contents needs a new version.

### Try a text widget

Create a folder named `local-label` in the inbox. Save this as its
`manifest.json`.

```json
{
  "manifestVersion": 1,
  "id": "org.example.local-label",
  "version": "1.0.0",
  "type": "bar-widget",
  "name": "Local label",
  "description": "Shows a short label on the bar.",
  "authors": [{ "name": "Example" }],
  "license": "MIT",
  "componentApiVersion": "1.0",
  "runtime": { "kind": "declarative-v1", "entrypoint": "payload/widget.json" },
  "requestedCapabilities": []
}
```

Create a `payload` directory inside `local-label` and save
`payload/widget.json` with this content.

```json
{
  "documentVersion": 1,
  "type": "text-pill",
  "text": { "literal": "Local" }
}
```

Refresh the inbox, review and install **Local label**, then choose **Add to
Bar**. The bar shows **Local**.

## Inspect and install a local archive

1. Choose **Install from file…** and select a local
   `*.hyprshelld-component` archive.
2. Review its identity, author, runtime, requested capabilities, dependencies,
   and content digest.
3. Install only a package whose contents and origin you trust.

Choose **Install component** to confirm, or **Cancel** to leave it unchanged.
For a package already installed, the confirmation instead says **Install
update**, **Reinstall**, or **Install older version** as appropriate.

Inspection checks structure and integrity; it is not a security audit or
project endorsement. HyprShelld has no online component store or background
package updater. A newly installed package is disabled and is not placed,
granted capabilities, or executed merely by installation.

HyprShelld can render plain-text, area and unit-converter widgets on the main
bar. The area widget can ask for permission to use approximate location.
An unsupported runtime, capability, or dependency keeps the package inactive.

## Try the unit converter

Copy the [Unit Converter folder](../examples/components/unit-converter) into
your plugin inbox. On Arch, the installed example is under
`/usr/share/doc/hyprshelld/examples/components/unit-converter`.
Open **Settings → Components**, select **Refresh**, review
**Unit Converter**, then choose **Install component** and **Add to Bar**.

Select **Convert** on the bar or connected frame. Choose Celsius to Fahrenheit
or Fahrenheit to Celsius, enter a temperature, then press **Enter** or choose
**Convert**. For example, 20 °C gives 68 °F. You can enter negative values and
up to three fractional digits, in the range −100,000 through 100,000 for
either input unit.

The shell runs the calculation offline on demand. Closing the panel or
disabling the widget cancels a pending conversion. If the sandbox is
unavailable the panel reports that the conversion could not be completed.

## Choose an area for a widget

Open the widget on the standalone bar or connected frame. Choose **Enter a city
or region**, type the name you want the widget to show, then choose **Save city**.
This works offline. Reopen the widget to see the saved city, change it, or clear
it. The choice belongs to this widget's installed version. Another widget can
have a different city.

To look up your current area, choose **Use my approximate location**.
The shell prompt identifies the third-party plugin by name and ID. Choose
the scope you want.

| Choice | When the widget can ask for an area |
| --- | --- |
| **Allow once** | Once, while this panel is open. The next request asks again. |
| **Allow while using this version** | On an explicit request while the widget is open. Applies to this installed package revision. |
| **Don’t allow** | Further requests are declined until you change the decision. |

Open **Settings → Components** and find the installed widget under **Bar
Widgets**. Choose **Revoke access** to clear a remembered allowance, or **Ask
next time** to clear a denial. Another plugin needs its own permission.
Closing the panel or locking the desktop cancels an outstanding request.

Automatic lookup requires the desktop's XDG Location portal, a working location
backend and the offline city list supplied by `gweather-locations` on Arch.
HyprShelld requests city-level accuracy and uses that list to find a nearby
city. The widget receives a label such as **Canberra area**. HyprShelld keeps
the detected result only for the open request. Your saved city remains available
the next time you open the widget.

If you decline access, or the desktop cannot determine a nearby city, you can
still enter one yourself. Widget permissions and the automatic time-zone setting
are independent.

## Add a compatible widget to the bar

Choose **Add to Bar** on a compatible, unplaced data-only widget. This adopts
its installed version, uses default settings for a newly configured widget,
creates an enabled instance, and appends it to the main bar. Existing matching
shared preferences are kept. Repeating the action does not create a duplicate.
Once placed, use the enable switch to hide or show it without losing its
position.

If one preserved instance is in an older inactive layout, **Add to Bar** reuses
that instance. If several preserved instances make the choice ambiguous,
Settings refuses to guess; review the reported state before continuing.

## Update or change versions

Choose another local package with the same component ID through **Install from
file…**. The review flow also covers reinstalling or downgrading.

If its contents changed, a previously configured widget offers **Use Installed
Version**. That action adopts the installed version, resets its shared settings
to that version's defaults, clears grants, and leaves it disabled. Existing
instances and placements are retained. Enabling it or choosing **Add to Bar**
is a separate second action.

Reinstalling a package that is still installed keeps its current enablement.
Reinstalling a package you explicitly removed requires enabling it again.
This also applies when you restore a missing package or return to a previously
used version. Its saved placement is available after you enable it.

## Configure or remove a package

Where a third-party package supplies a compatible data-only settings schema,
**Configure** opens trusted Settings controls. Packages cannot insert their
own QML or JavaScript into Settings.

1. Select **Configure** on that package.
2. Edit the available shared preferences.
3. Select **Save** to submit them. The dialog closes; check the component row
   and page for any reported save error.

**Reset** changes the dialog's draft to the package defaults; select **Save**
to persist it. Closing without Save leaves those edits unapplied. This differs
from the Bar's automatically saved Reset controls.

If a package defines instance-specific settings, the dialog shows a notice
instead of controls for those fields. The currently supported plain-text widget
has no separate instance-configuration editor; the notice does not provide an
additional editing action.

Component preferences, including local file and directory choices, are stored
in owner-only configuration files.

**Remove** uninstalls a third-party package, turns it off and clears its
grants. Its preferences and placements are kept for possible reinstallation.
Your original archive or inbox folder stays on disk. Refresh keeps the
removed version hidden. **Hide this version** on an uninstalled candidate keeps that
version out of the default list. Choose **Show hidden folders** to review
it again. A different version with changed contents appears on the next refresh.

## If a component cannot run

If all enable switches are unavailable, read the page warning: the catalog and
saved settings may be disconnected, disagreeing while loading, or read-only.
Wait for them to reconnect; reinstalling a widget does not repair a missing
configuration service. See [service status](managing.md#check-status).

A widget whose activation did not complete can be quarantined. Its row offers
**Try Again** for that exact version, keeping saved preferences and placement.
An interrupted activation does not by itself prove the package caused a crash.

If recovery data cannot be trusted, automatic third-party safe mode keeps
third-party features inactive while built-in features remain available. There
is no manual safe-mode toggle or exit action; follow the warning and preserve
the affected data before seeking help.

A damaged installed tree or receipt is left out of the catalog so healthy
components remain available. Selecting the same trusted archive can repair
missing or corrupt contents when its storage directory is safe. Unsafe
symlinks or non-directory entries require separate inspection; do not delete
an entire component store to repair one package.

See [Troubleshooting](troubleshooting.md) for service errors and saved files.
