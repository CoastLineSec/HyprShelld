# Keep your own Hyprland Lua

[User guide](index.md) · [Hyprland](hyprland.md)

Use `user-custom.lua` for behavior you deliberately maintain yourself,
such as a callback or a startup command. Hyprland loads it **after** the
managed settings. An override here wins even when Settings shows a
different saved value.

## Which file to edit

The default path is `~/.config/hypr/user-custom.lua`. With a custom
`XDG_CONFIG_HOME`, use `hypr/user-custom.lua` under that directory.
HyprShelld creates a private placeholder if the file is absent. Ordinary
Settings changes preserve an existing file. Keep an independent backup,
especially before rerunning Setup.

## Retain settings from an existing configuration

Before [taking control](displays.md#before-the-first-change-take-control),
back up your old entrypoint and included files. Bring across only the
statements you want to keep. Check for duplicate bindings, conflicting
rules or startup commands that launch a second panel.

**Never load the managed `hyprland.lua` from this file.** That creates
a loop. Leave the generated modules and saved JSON untouched.

## Clear a managed loader conflict

Saving an identical copy of the current loader is fine. If you edited
`hyprland.lua`, Settings pauses managed changes to preserve your work.
Back up your edited file separately and move any custom lines you want
to keep to `user-custom.lua`.

Under `~/.config/hypr/` (or `$XDG_CONFIG_HOME/hypr/`), read
`hyprshelld/entrypoint-ownership.json` and look up `activationNonce`.
Copy the exact contents of `hyprshelld/generations/<activationNonce>/hyprland.lua`
back to the top-level `hyprland.lua`. Use a regular file owned by you,
without extra hard links or group or other write permission. Leave the
generated files and ownership record in place. A paused display restore
retries automatically after this repair. If Settings asks you to restart
the service after an interrupted Apply or Take control, follow that advice
after restoring the previous file. If the record or matching generation is missing,
keep your backup and see [recovery](setup/recovery.md).

If Hyprland enters safe mode during a display test, HyprShelld can put
the previous loader back without reloading it. Settings stays locked
until Hyprland confirms the layout in a normal session. Save your work,
then sign out and sign in again to complete the restore.

## Make a small change

For example, to control window rounding in Lua, add this block to your file.

```lua
hl.config({
    decoration = {
        rounding = 10,
    },
})
```

Review any snippet first. Lua can execute commands. Save a copy of the
working file before editing. When ready, `hyprctl reload` reloads the
**live** configuration. Avoid reloading during a display test or to force
a staged change. Startup-only changes still require a new session.

## Undo an override

Remove the block to hand rounding back to Settings. If loading fails,
check `hyprctl configerrors`, correct the file or restore your backup,
then reload when safe.

**Restore last working configuration** only restores managed settings.
Your own Lua remains in place. See the [configuration locations](displays.md#configuration-locations)
and the [Hyprland wiki](https://wiki.hypr.land/) for version-specific syntax.
