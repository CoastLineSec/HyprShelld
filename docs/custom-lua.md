# Custom Lua

[User guide](index.md) · [Configure Hyprland](hyprland.md)

Use `user-custom.lua` for your own Hyprland Lua configuration that does not
belong in a Settings editor. Examples include a callback, a plugin's own
configuration, or a startup command you intentionally manage yourself.
Prefer a guided editor when it supports the change you want.

## Which file to edit

With standard paths, your file is:

```text
~/.config/hypr/user-custom.lua
```

If you set `XDG_CONFIG_HOME`, use `hypr/user-custom.lua` below that directory.
The file is loaded **after** the managed modules, so it can override managed
scalar values or add further rules and bindings. It is not read back into the
Settings controls.

HyprShelld creates a private placeholder only when this path is absent. It
does not rewrite or delete an existing file, change its permissions, or
validate its contents as a Settings draft. Keep your own backup and protect
the file as you would other executable configuration.

Do not edit `hyprland.lua`, the generated modules, or the saved desired-state
JSON as a way to customize the desktop. Those files are managed by the service;
unexpected edits can block configuration changes. See
[configuration locations](displays.md#configuration-locations).

## Retain settings from an existing configuration

Before [taking control](displays.md#before-the-first-change-take-control),
review your old entrypoint and any files it loads. Taking control replaces the
entrypoint; it is not an import or conversion of the old configuration.

1. Keep an independent backup of the old configuration and its included files.
2. Decide which preferences you will set in the UI and which custom behavior
   you will continue to maintain yourself.
3. Move only the latter into `user-custom.lua`, using Lua syntax supported by
   the installed Hyprland version.
4. Check for duplicate bindings, rules, environment assignments, and startup
   commands before activating the managed configuration.

Do not make the custom file load the new managed entrypoint: that creates a
configuration loop. Do not load the entire old entrypoint blindly; it may
start another bar, wallpaper renderer, or other conflicting process.

HyprShelld's preserved original entrypoint is recovery material, not a user
configuration editor or an automatic **Stop managing** action.

## Make a small change

Edit the custom file in your normal text editor. A minimal scalar override
uses native Hyprland Lua, for example:

```lua
-- Example only: keep this preference here OR manage it in Settings.
hl.config({
    decoration = {
        rounding = 10,
    },
})
```

This overrides the managed rounding value when loaded. Settings can still
show its own saved value, so keeping the same preference in both places is
confusing. Remove your override when you want Settings to control it again.

Some changes can be reloaded; startup-only behavior requires a normal new
session. Follow the installed Hyprland version's rules. When you are ready
to reload the current configuration deliberately, Hyprland provides:

```sh
hyprctl reload
```

This is a live compositor action, not a syntax-only check, a Settings save, or
a timed display test. The loaded Lua can execute commands. Do not use a manual
reload during a display test or as a way to force staged Settings changes into
the current session. Check the on-screen error report and, if needed:

```sh
hyprctl configerrors
```

Correct the custom file if it fails to load, then retry only when safe. A
successful reload does not demonstrate that every rule or callback behaves as
intended.

## Understand the boundary

Lua configuration is code, not a sandbox. Review snippets before using them;
do not paste commands or callbacks from an untrusted source merely because
they are presented as theme configuration.

Changing the custom file does not create a new Settings revision. It can
affect the result of later managed reloads, and Settings cannot explain every
effect of your code. Keep custom rules narrow and document why each override
exists in comments.

**Restore last working configuration** restores managed settings, not the
contents of your custom file. If custom Lua causes a problem, undo that edit
from your own backup as well; repeatedly restoring managed settings will not
remove the override. For other failures, see
[configuration recovery](troubleshooting.md#configuration-recovery-messages).

Consult the [official Hyprland configuration documentation](https://wiki.hypr.land/)
for Lua syntax and extension APIs, selecting the version closest to your
installed compositor rather than assuming the latest examples apply.
