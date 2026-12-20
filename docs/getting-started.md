# Getting Started

[User guide](index.md) · [Installation](installation.md)

Start with the shell and Settings, then opt into the features you want.
Installing HyprShelld does not require handing it your Hyprland configuration.

## Before you begin

You need an existing Arch Linux x86-64 desktop with a working Hyprland session,
a systemd user manager, and a user D-Bus session. HyprShelld does not install or
configure a display manager or create a separate login session for you.

The current source targets **Hyprland 0.57.2** with Lua configuration,
**Quickshell 0.3.2**, and **hyprsunset 0.4.0**. Other dependencies and their
minimum versions are declared by the [Arch recipe](../packaging/arch/PKGBUILD.in).
Read [Installation](installation.md) before building: the available workflow is
a local source snapshot, not a supported desktop release.

You can check installed package versions without starting the shell:

```sh
pacman -Q hyprland quickshell hyprsunset hyprpaper hyprwire hyprpicker
```

Do not bypass dependency pins or downgrade individual packages blindly to make
a newer Arch installation fit. Use a compatible test environment when your
installed stack does not match.

For upstream configuration reference, select your release in the
[Hyprland wiki](https://wiki.hypr.land/); its default pages describe latest git,
which may differ from this build.

## If you already use another shell

Keep your existing configuration and a way to reopen a terminal. Running two
shells can give you duplicate bars and competing shortcuts. Wallpaper renderers
and Night Light tools can also conflict.

For the first test, use [manual startup](managing.md#start-for-this-session)
rather than enabling HyprShelld at login. Stop only the existing components you
deliberately want to replace, using their own documented controls. HyprShelld
does not disable another shell or rewrite its startup configuration for you.

Wallpaper management and Night Light start off disabled. They will not adopt
or kill an unrelated hyprpaper or hyprsunset process. Leave those features off
until you have chosen which application should manage them.

## First launch

1. Follow [Installation](installation.md), then return here.
2. From a terminal inside your working Hyprland session,
   [start HyprShelld](managing.md#start-for-this-session).
3. Open **HyprShelld Settings** from an application launcher, or run
   `hyprshelld-settings`. The Bar page is the initial destination.
4. Check the sidebar's desktop status. If a service failed, follow
   [Troubleshooting](troubleshooting.md) before changing compositor settings.
5. Select the bar's Launcher button. In **Settings → Searchd → Experience**,
   try **Open Full launcher** and **Open Search bar**, then choose your default.

**Super+Space** works only when the corresponding binding is present in your
active Hyprland configuration. Starting the shell does not attach bindings to
an unmanaged configuration. Use the bar button or Settings actions first;
see [Searchd shortcuts](launcher.md#managed-shortcut) for the managed behavior.

## Make it yours

Begin with settings that do not need compositor takeover:

1. Adjust the [Bar](bar.md) height and workspace-switcher presentation.
2. Choose light or dark appearance and your [Colors](colors.md) palette.
3. Set your [Searchd](launcher.md) Favorites and preferred Web engine.
4. Optionally enable [Wallpaper](wallpaper.md), choose Quiet Peaks or your own
   images, and save the assignment.

File and folder indexing is off with no selected folders. Contents, metadata,
GPS, excerpts, hidden items, symlinks, and mounted/remote filesystem options
are also off. Choose folders and privacy options deliberately before enabling
search. Web search opens the default browser only when you activate its result.

Use [Settings basics](settings.md) to learn which controls save automatically
and which keep a draft.

## Before managing Hyprland

**On stock Hyprland 0.57.2**, leave your existing Lua configuration in place.
Settings can discover displays and input devices. It keeps compositor changes
and shortcut editing read-only. Shell preferences remain available. Existing
bindings that run another shell still call that shell.

On releases supported by the managed configuration editor, **Take control**
in Displays is a separate, explicit action. It replaces
`~/.config/hypr/hyprland.lua` with HyprShelld's managed loader. It does
**not** import the previous file's settings.

Read the [complete takeover guidance](displays.md#before-the-first-change-take-control)
before confirming. Back up your configuration and review the custom Lua you
want to retain. User-owned `user-custom.lua` loads after managed settings and
can override what Settings displays.

HyprShelld preserves the original entrypoint as recovery material, but Settings
does not provide **Stop managing**. Stopping or uninstalling the shell does not
restore that original. Do not remove the managed loader, generated files, or
state as an uninstall shortcut.

You can keep using the bar, Searchd, shell colors, and wallpaper preferences
without taking control of Hyprland.

## Next

[Settings basics](settings.md) · [Start, stop, update, and remove](managing.md) ·
[Troubleshooting](troubleshooting.md)
