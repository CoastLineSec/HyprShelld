# Update, remove or recover a plugin

[User guide](../index.md) · [Components](../components.md)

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
3. Select **Save** to submit them. The dialog closes. Check the component row
   and page for any reported save error.

**Reset** changes the dialog's draft to the package defaults. Select **Save**
to persist it. Closing without Save leaves those edits unapplied. This differs
from the Bar's automatically saved Reset controls.

If a package defines instance-specific settings, the dialog shows a notice
instead of controls for those fields. The currently supported plain-text widget
has no separate instance-configuration editor. The notice does not provide an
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

If every switch is dimmed, check the page warning. The catalog and
saved settings may be disconnected, disagreeing while loading, or read-only.
Wait for them to reconnect. Reinstalling a widget does not repair a missing
configuration service. See [service status](../managing.md#check-status).

A widget whose activation did not complete can be quarantined. Its row offers
**Try Again** for that exact version, keeping saved preferences and placement.
An interrupted activation does not by itself prove the package caused a crash.

If recovery data cannot be trusted, automatic third-party safe mode keeps
third-party features inactive while built-in features remain available. There
is no manual safe-mode toggle or exit action. Follow the warning and preserve
the affected data before seeking help.

A damaged installed tree or receipt is left out of the catalog so healthy
components remain available. Selecting the same trusted archive can repair
missing or corrupt contents when its storage directory is safe. Unsafe
symlinks or non-directory entries require separate inspection. Do not delete
an entire component store to repair one package.

See [Troubleshooting](../troubleshooting.md) for service errors and saved files.
