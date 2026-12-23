# Set a startup variable

[User guide](index.md) · [Hyprland](hyprland.md)

Open **Settings → System → Environment** to change values that apps
inherit when they start. Existing processes keep their current values.
Keep a record of working graphics and display variables before changing
them. A bad value can prevent the next session from starting.

## Example — request a larger cursor

1. Choose **Add variable**, or **Edit** the existing `XCURSOR_SIZE` row.
2. Enter `XCURSOR_SIZE` as **Variable name** and `24` as **Value**.
3. Keep **Startup owner** set to **Hyprland startup**.
4. Choose **Done**. Check the full list and choose **Save & apply**.
5. Wait for confirmation that the change is ready for the next sign-in.
   Sign out and back in when ready, then reopen the app.

Apps decide whether they honor this variable. If nothing changes, check
which process starts the app and whether another startup source sets the
same name.

## Choose where a variable applies

- **Hyprland startup** supplies the value through Hyprland's Lua configuration.
- On 0.57.2, **Hyprland and D-Bus activation** also publishes the value
  for newly activated services. This can affect services started through
  D-Bus or the systemd user manager.
- **UWSM session environment** records are preserved. Publishing them
  is unavailable, so an existing UWSM row blocks saving the list. Review
  which startup process should own it before changing it.

## Enter a literal value

Use absolute paths. The editor takes `$HOME`, `~`, quotes and commands
literally. Omit `export` and enter each name and value separately.
**Keep passwords and tokens out of these fields.** The configuration and
generated Lua contain the values.

You can save 512 unique names. Use up to 128 ASCII letters, digits or
underscores, starting with a letter or underscore. A value can be empty
or up to 4096 characters and cannot contain NUL.

## Remove or undo a change

**Remove** deletes a draft entry. Leaving its value blank sets an empty
value instead. **Move up** and **Move down** change the order.
**Discard draft** restores the saved list. **Reset to defaults** prepares
an empty list. Save to make a removal persistent.

Removing a variable or switching its owner leaves previously imported
values in the running session. See [activation and recovery](hyprland.md#know-when-a-change-takes-effect).
