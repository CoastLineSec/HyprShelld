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

## Inspect and install a local package

1. Choose **Install from file…** and select a local
   `*.hyprshelld-component` archive.
2. Review its identity, author, runtime, requested capabilities, dependencies,
   and content digest.
3. Install only a package whose contents and origin you trust.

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
its installed digest and default settings, creates an enabled instance, and
appends it to the main bar. Repeating the action does not create a duplicate.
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
own QML or JavaScript into Settings. Instance-specific choices belong with
their placement; shell applications keep application preferences in their own
interface.

Component preferences, including local file and directory choices, are stored
in owner-only configuration files.

**Remove** uninstalls a third-party package but retains dormant preferences and
placements for possible reinstallation. It does not delete the original
archive you selected.

## If a component cannot run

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
