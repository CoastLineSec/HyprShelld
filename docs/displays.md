# Displays

[User guide](index.md) · [Hyprland](hyprland.md)

Open **Settings → Displays & sound → Displays**. Select **Refresh** if a
connected screen is missing. You can inspect the layout before giving
HyprShelld control. For the laptop backlight, choose **Displays & sound →
Brightness**.

## If Settings reports a folder problem

If you use a dotfile manager, keep real folders in both locations.
HyprShelld cannot use symbolic links anywhere on the paths to
`~/.config/hypr/hyprshelld` or `~/.local/state/hyprshelld/compositor`.
You must own your home directory and the folders beneath it on both paths.
They cannot be writable by the group or others. The two final folders must
have permissions `0700` (private to you). Special bits such as an inherited
setgid bit are allowed. The same checks apply to custom XDG paths.

Back up your files before correcting the named path. HyprShelld does not
replace links or change permissions. Move all your files back, including
saved settings and generated folders. When a path is missing at startup,
Settings waits for it and retries automatically within about 30 seconds
after you restore it. If you removed it intentionally, use **Restart** for
**Compositor settings** under **Desktop services** only when prompted.

If you replaced a folder while the service was running, check that **all
your files** are in the new folder before using **Restart** for **Compositor
settings** under **Desktop services**. Putting the original folder back
clears the conflict automatically.

## Before the first change (take control)

**Take control** replaces `~/.config/hypr/hyprland.lua`. HyprShelld does
not import the old file or offer a **Stop managing** button.

1. Back up your current configuration and every file it loads.
2. Review the startup commands, rules and shortcuts you want to keep. Move
   only the custom Lua you intend to maintain to [user-custom.lua](custom-lua.md).
3. On **Displays**, choose **Take control**. Read the confirmation. **Escape**
   cancels without changing the compositor.
4. Confirm when ready. HyprShelld preserves the original file or its absence
   privately and checks the new configuration. If activation fails, it
   attempts to restore the previous file and configuration provider.

## Prepare a layout

Select a numbered display to see its controls below the canvas. Clicks
leave automatic positioning intact. Drag a display to place it manually.
Guides show matching edges and centers. Hold **Shift** to move freely or
turn off **Snap displays** to remember that choice in Settings.

Use **Undo** to step back through edits. **Reset to current layout**
restores saved placement, modes, scaling, orientation, mirrors and enabled
displays. It keeps unrelated edits such as HDR. **Discard draft** clears
all display edits. Only **Test changes** sends the layout to Hyprland.

[Mirroring, HDR, scaling and reconnecting a monitor](hyprland/monitors.md)

## Test, keep, or revert changes

Test only when you can see and recover the physical screens. Wait for
pending changes to take effect, including any that need another sign-in.

1. Choose **Test changes**. Check **every** screen and move the pointer
   between them.
2. Within **15 seconds**, choose **Keep changes** in the window that began
   the test. Choose **Revert now** to return immediately.
3. If you lose the picture, wait for the timeout. Closing the window,
   disconnecting a screen or losing verification also triggers rollback.
   A driver or hardware failure can still prevent recovery.

## Status and recovery messages

If HyprShelld’s generated files are missing, **Displays** can offer two
ways to prepare a new configuration from the saved compositor settings.

- **Restore last working settings** uses the last settings HyprShelld
  successfully applied. This replaces pending changes.
- **Start fresh** returns compositor settings, including display rules and
  shortcuts, to HyprShelld defaults.

Review the prompt before confirming. Both choices back up the previous
settings and leave the running desktop, `hyprland.lua` and
`user-custom.lua` unchanged. Check [your custom Lua](custom-lua.md) for
references to files you removed. When ready, choose **Take control** to
apply the prepared settings.

If this session started with the packaged fallback, the personal file
takes effect at your next normal sign-in. You can review the connected
displays in the meantime. [How first sign-in works](desktop/login-startup.md#start-with-a-fresh-configuration)

If **Display recovery needs attention** appears, pause further changes.
[Review the status and recovery steps](hyprland/monitors.md#when-a-test-is-blocked).

## Configuration locations

| Purpose | Default path |
| --- | --- |
| Active entrypoint | `~/.config/hypr/hyprland.lua` |
| Your overrides, loaded last | `~/.config/hypr/user-custom.lua` |
| Managed files and private original | `~/.config/hypr/hyprshelld/` |
| Saved and last working settings | `~/.local/state/hyprshelld/compositor/desired.json` and `last-good.json` |
| Backup from the most recent missing-file recovery | `previous-desired.json`, `previous-last-good.json` and `previous-activation.json` in the same directory |

Custom XDG paths use `XDG_CONFIG_HOME` and `XDG_STATE_HOME`. Once managed,
edit only `user-custom.lua` directly.
