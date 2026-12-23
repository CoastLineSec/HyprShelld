# Environment variables

[User guide](index.md) · [Hyprland configuration](hyprland.md)

Use **Settings → Hyprland → Environment** to set named values for the next
Hyprland session. Applications use environment variables for choices such as
cursor size or toolkit behavior. This page is not a shell-command editor.

## Before changing a variable

Read the [takeover warning](displays.md#before-the-first-change-take-control)
if HyprShelld does not already manage your configuration. Opening this page
does not import existing Lua or change your session.

Choose variables for a specific need, not a list of generic performance tweaks.
Incorrect display-backend or graphics variables can prevent the next session
from starting. Keep a copy of your working choices before changing them.

The default **Startup owner** is **Hyprland startup**. **UWSM session
environment** appears in the editor, but publishing to UWSM is unavailable.
Do not change an existing UWSM record to Hyprland merely to bypass that warning:
the two owners do not provide the same environment to services and applications.

## Add or edit a variable

1. Select **Add variable**, or **Edit** on an existing row.
2. Enter **Variable name**, for example `XCURSOR_SIZE`.
3. Enter **Value**, for example `24`, without surrounding shell quotes.
4. Keep **Startup owner → Hyprland startup** for a managed Lua variable.
5. Select **Done** to close the row editor, then **Save & apply** to save the
   complete environment draft and prepare it for the next sign-in.
6. Wait for the saved-for-next-sign-in status. Save your work and sign out and
   back in normally when convenient; HyprShelld does not do this for you.

The example sets an environment value, not a cursor theme installation or a
promise that every application obeys it. The illustration shows the equivalent
Lua; you do not need to copy it into another file.

**Done** is not Save. Existing processes keep their current environment, and
successful preparation is not evidence that the value is active in them.
On Hyprland 0.57.2, select **Hyprland and D-Bus activation** if newly
activated services should inherit this variable too. Settings adds the optional
third argument to `hl.env()` for this variable only. This can affect services
started by D-Bus or the systemd user manager. Switching the owner back does
not clear a value already imported into a running session.

### Values are literal

Enter the final value you want. `$HOME`, `${XDG_RUNTIME_DIR}`, `~`, shell
commands and Lua expressions are not expanded by this editor. For a path,
enter its actual absolute location. Do not paste `export NAME=value` into the
name or value field.

The page accepts up to 512 variables. Names are unique, at most 128 characters,
and start with an ASCII letter or underscore followed by letters, digits or
underscores. Values can be empty, contain at most 4096 characters, and cannot
contain NUL. Empty means an empty value, not removal of the record.

Treat these as configuration, not secret storage. Saved values appear in the
managed configuration and generated Lua; avoid putting passwords or access
tokens here, and redact values before sharing diagnostics.

## Reorder, remove, or reset

- **Move up** and **Move down** preserve your chosen emission order. Names
  remain unique; order does not allow a second assignment with the same name.
- **Remove** removes that row from the draft. Save to prepare its removal.
- **Discard draft** restores the complete saved environment list.
- **Reset to defaults** prepares an empty managed list. It does not save until
  you select **Save & apply**, and does not clear variables supplied by your
  normal session or custom Lua.

Removing a variable does not unset it in already-running processes. If another
startup source supplies the same name, it may still be present next sign-in.

## If changes cannot be saved or do not take effect

**Load current settings** discards a conflicting draft and loads the newer saved
list. **Refresh** updates service information; it is not an Apply action.

If any row still uses UWSM ownership, the whole environment save is blocked.
Existing records stay visible and preserved. Keep them until you deliberately
decide which startup owner should supply those values.

A display test, read-only configuration, unavailable service/catalog, changed
managed entrypoint, or unsettled shared visual change can also lock editing.
Read the warning and [recovery guidance](troubleshooting.md#configuration-recovery-messages)
instead of editing service-owned JSON.

If saving succeeded but preparation failed, **Retry apply** retries the saved
configuration. **Restore last working configuration** affects all managed
compositor settings, not just environment variables; review its confirmation.
After a successful sign-in, check whether the application inherits from
Hyprland or another launcher/service, and whether custom Lua or another startup
source assigns the same name.

For variable meanings and UWSM-specific setup, consult the
[Hyprland environment reference](https://wiki.hypr.land/0.57.0/configuring/core/environment-variables/).
Check [compositor compatibility](hyprland.md#compositor-compatibility) for newer sessions.
