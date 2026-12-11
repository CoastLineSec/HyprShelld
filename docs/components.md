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

Enable **Audio** in **Bar Widgets** to show the speaker, volume slider and
default output picker. Disabling the widget keeps the Audio service running.
[Adjust volume and choose an output](bar.md#adjust-volume-and-choose-an-output).

Enable **Microphone** for input gain, mute and the default microphone picker.
Its placement and visibility are independent of Audio. Both use the Audio service.
[Adjust microphone gain and choose an input](bar.md#adjust-microphone-gain-and-choose-an-input).

Enable **Notifications** in **Bar Widgets** to show the bell in its saved
position. Click the bell to read and dismiss active items from the configured
notification provider. See the [bar guide](bar.md#read-active-notifications).

**Calendard** appears under **Shell Applications**. Enabled means available to
launch, not started automatically. Its preferences live inside the
[Calendard application](calendard.md). Save or discard an open draft before
disabling it; your saved events, accounts and preferences are retained.

**Emaild** is also a Shell Application, with an independent background engine.
Enabling the component makes the application available; it does not grant
access to a connected mailbox. Grant each account separately in **Settings →
Online Accounts**. Disabling Emaild first checkpoints its local stores and
retains profiles, drafts, queued work and preferences. See [Emaild](emaild.md).

## Inspect and install a local package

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

The supported third-party visual runtime is a limited,
data-only plain-text bar widget. A package may be inspectable and installable
without having a compatible runtime; do not assume that every listed component
type can run. Data-only widgets cannot request capabilities or dependencies.
Unsupported requests leave a package installed but disabled.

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

An exact reinstall of previously reviewed bytes can make a retained enabled
state and placement effective again. Review the existing configuration before
reinstalling if you do not want that behavior.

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

**Remove** uninstalls a third-party package but retains dormant preferences and
placements for possible reinstallation. It does not delete the original
archive you selected. Read the confirmation and choose **Remove** to proceed
or **Cancel** to keep it installed.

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
