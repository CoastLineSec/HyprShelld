# Settings

[Back to the HyprGlassShell Wiki](../index.md)

HyprGlassShell Settings is a separate application. It does not require the shell
to be running, and opening it does not start the shell, so a configuration value
that stops the shell booting can still be corrected.

```sh
hgs settings
```

Running the command again focuses the open window rather than opening a second
one.

## How settings are organised

**A setting lives where its effect lives, not where its configuration file
lives.** There is no Hyprland category. Compositor options are reached through
the task they perform: pointer speed under Mouse & Touchpad, window rounding
under Appearance, key bindings under Shortcuts, monitor layout under Displays.

The names a compositor option is known by are still searchable. Searching
`dwindle` finds Windows › Layout even though no page displays that word.

The sidebar is flat. Groups are headings, never collapsible sections, and depth
comes from drill-in pages that keep a back button and a title.

## Categories

| Group | Categories |
| --- | --- |
| | Home |
| Shell | Dash Panel · Dock · Frame · Desktop Widgets · Launcher · Notifications |
| Appearance | Appearance · Fluid Glass · Wallpaper |
| Desktop | Windows · Workspaces · Shortcuts |
| Devices | Displays · Sound · Keyboard · Mouse & Touchpad · Printers · Power |
| Network | Wi-Fi · Network · Bluetooth |
| Apps & Session | Enhancements · Default Apps · Startup · Lock & Login |
| System | Users · Time & Language · Privacy & Security · Accessibility · Advanced · About |

A category with no settings yet is not shown. To see the whole structure while
it is being filled in, set `HGS_SETTINGS_SHOW_PLANNED=1`; categories with
nothing in them appear greyed.

## Current pages

Five pages have settings today.

| Page | Contents |
| --- | --- |
| Home | Shell state, connected monitors, and shortcuts into other pages |
| Dash Panel | Name, visibility, edge, monitor targeting, material and floating geometry |
| Fluid Glass | Whether shell panels use the glass material |
| Advanced › Diagnostics | What the shell is doing now, and how much it logs |
| About | Version and locations |

Home and About are read-only. The rest write `config.json` and then ask the
running shell to reload; see
[Changing configuration from Settings](../configuration/index.md#changing-configuration-from-settings).

### Dash Panel

The panel's Fluid Glass switch is an override, not a master. It only has an
effect while Fluid Glass is on for the whole shell, which is set on the Fluid
Glass page.

Choosing **Selected Monitors** starts from the monitors currently connected,
because selecting specific monitors without naming any is not a configuration
the shell will load. For the same reason the last selected monitor cannot be
turned off; switch back to **All Monitors** instead. A monitor that is
configured but disconnected stays listed and is marked, rather than being
dropped.

Changing any panel setting writes the panel's identity alongside it, and raises
a version 1 file to version 2. Version 1 has no panel section, so a panel
written into one would never reach the shell.

Reading shell state and requesting a reload both go to the running shell.
Neither starts one, so Settings reports that the shell is not running rather
than launching it.

## Appearance

The window follows the user's GTK theme, colour scheme, icon theme, font and
scaling with no HyprGlassShell overrides.
