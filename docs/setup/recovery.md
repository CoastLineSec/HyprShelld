# Recover settings and back up your files

[User guide](../index.md) · [Troubleshooting](../troubleshooting.md)

## When settings cannot be saved

Check the reason before retrying:

- **Invalid draft:** correct the marked field or discard that draft.
- **Changed elsewhere / Review:** your local draft is retained. Load current
  settings explicitly before continuing; do not overwrite the saved JSON.
- **Feature disabled:** re-enable the built-in feature in Components.
- **Service unavailable:** leave Settings open for reconnection; displayed
  values may be the last values it could read.
- **Read-only or newer format:** the file is preserved, not overwritten.
  Use a compatible service version and keep the existing copies.

Core preferences and component preferences have separate recovery copies.
A **Bar settings** warning can disable height, shared-spacing, and border
controls. A workspace-settings warning can affect only the **Workspaces** card,
for example when the component catalog or placement cannot be read. A complete
configuration-service outage can affect both. This differs from intentionally
turning the switcher off.

A retained preview is not evidence that saving is available. Each area refreshes
and re-enables its controls when its own service and state become usable.

## Configuration recovery messages

**Restored from the last known good copy** means the named area's active file
was missing or damaged and a valid recovery copy was used. Review the recovered
choices.

**Safe defaults are in use** means neither copy of that area was usable and
defaults were written. Other independently stored areas are not reset by that
message.

Before restoring damaged shell preferences, Configd saves the original bytes
beside `settings.json`. When both copies are unusable, it also preserves the
damaged recovery copy beside `settings.last-good.json`. Identical copies share
a single backup. Look for `settings.damaged-*.json` in the two folders below.
Each folder keeps up to five private backups. They can contain personal paths
and preferences. Review them locally before sharing any details.

If either message keeps returning, preserve both the active and recovery files
before seeking help. Do not delete either as a first step. A newer unsupported
recovery file can also leave readable active choices read-only.

Managed Hyprland recovery is separate. **Retry apply** retries the exact saved
configuration; some changes can reload now while others are staged for the next
sign-in. A staged configuration is not wholly active just because revision
numbers match. Once it is staged, the retry action may disappear until another
preparation is needed.

**Restore last working configuration** asks for confirmation before replacing
pending settings across the compositor. It does not limit restoration to the
current page, undo takeover, or recover shell color/Favorites preferences.
Read [Appearance recovery](../appearance.md#restore-the-last-working-configuration)
and [display recovery](../displays.md#status-and-recovery-messages) first.

## Configuration locations

These are the default locations. If you set `XDG_CONFIG_HOME`,
`XDG_STATE_HOME`, `XDG_DATA_HOME`, or `XDG_CACHE_HOME`, the corresponding paths move beneath
those directories.

| What is stored | Default location |
| --- | --- |
| Shell preferences | `~/.config/hyprshelld/settings.json` |
| Shell preference recovery copy | `~/.local/state/hyprshelld/settings.last-good.json` |
| Component preferences and placements | `~/.config/hyprshelld/components.json` |
| Component preference recovery copy | `~/.local/state/hyprshelld/components.last-good.json` |
| Installed local component packages | `~/.local/share/hyprshelld/components/` |
| Component catalog transaction state | `~/.local/state/hyprshelld/componentd/` |
| Derived local search index | `~/.cache/hyprshelld/searchd/filesystem.sqlite3` |
| Managed Hyprland desired state | `~/.local/state/hyprshelld/compositor/desired.json` |
| Last working managed Hyprland state | `~/.local/state/hyprshelld/compositor/last-good.json` |
| Managed entrypoint | `~/.config/hypr/hyprland.lua` |
| User-owned custom Lua, loaded last | `~/.config/hypr/user-custom.lua` |
| Generated Lua, ownership data, private original and activation records | `~/.config/hypr/hyprshelld/` |

Ordinary Settings changes preserve `user-custom.lua`. The other files are
service-owned state or generated output, not a second Settings interface.
Keep related managed configuration and state together in a backup. The
pre-takeover original and the last working managed state serve different
purposes; see [Displays](../displays.md#configuration-locations).

Keep local component package data with component preferences when backing up
third-party widgets. The search index is derived data and is not needed to
restore preferences; use Searchd's rebuild controls to recreate it. It may
contain private extracted material, so do not include it in a public report.
