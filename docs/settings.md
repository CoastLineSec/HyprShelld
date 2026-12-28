# Settings

[User guide](index.md) · [Desktop](desktop.md)

Open **HyprShelld Settings** from the launcher. The window opens to **Appearance**. Choose **Bar & dock** to preview a different layout. The grid button in the title bar opens **All settings**, including the **Home** preview of the display you're on. Move the window to another display to see its layout.

## Open Settings

Run `hyprshelld-settings` from a terminal, or pick a widget's settings shortcut to land on that feature. Settings can open while the shell is stopped. Start the shell to change service-backed preferences.

1. Press **Ctrl+F** outside a text field. Try `autohide`, `keyboard layout` or `decoration.blur.variant`.
2. Use **↑** and **↓** to select a result. Press **Enter** to open it or **Esc** to clear the search.
3. Choose **Back** or press **Alt+Left** to return. In a narrow window, **Menu** opens the sidebar.

## Where to look

<a id="check-graphical-authentication"></a>
<a id="check-screen-sharing-and-capture"></a>
<a id="choose-a-bluetooth-adapter"></a>
<a id="choose-what-appears-in-the-power-menu"></a>
<a id="customize-audio-devices"></a>
<a id="make-this-computer-discoverable"></a>
<a id="manage-a-paired-device"></a>
<a id="manage-saved-network-credentials"></a>
<a id="manage-saved-wi-fi-networks"></a>
<a id="manage-the-firewall"></a>
<a id="pair-a-new-device"></a>

| Sidebar group | Common tasks |
| --- | --- |
| Desktop & panels | Arrange [widgets](bar.md), [dock and frame](desktop/dock.md) or [search](launcher.md) |
| Appearance | Choose a [style](appearance.md), [palette](colors.md) or [wallpaper](wallpaper.md) |
| Displays & sound | Set [scale](displays.md), [brightness](desktop/power.md), [Night Light](appearance-automation.md) or [audio](desktop/audio.md) |
| Input & devices | Manage [keyboard profiles](input.md), [shortcuts](keyboard-shortcuts.md) and [Bluetooth](desktop/bluetooth.md) |
| Windows & workspaces | Change [tiling](windows-layout.md), [workspaces](workspaces.md) or [rules](rules.md) |
| Network & sharing | Connect to [Wi-Fi, Ethernet or VPN](desktop/network.md) and test [screen sharing](desktop/portals.md) |
| Apps & accounts | Set up [accounts](online-accounts.md), [Files](files.md), [Weather](weather.md) and [components](components.md) |
| Privacy & security | Configure [locking](lock-login.md), [incoming connections](desktop/firewall.md) and [permissions](permissions.md) |
| System | Adjust [power](desktop/power.md), [time](time.md), [environment](environment.md) or [desktop services](managing.md) |

Use [All Hyprland options](hyprland.md) at the bottom of the list to look up a key. The **Changed** filter shows saved overrides and current edits.

## Save changes

- Bar layout changes save as you select an option or release a slider. A page with **Save** keeps a draft until you select it.
- **Unsaved** marks a draft you can return to while Settings stays open. **Review** signals a conflict. **Load current settings** replaces that draft.
- **Save & apply** attempts a reload. **Staged** means some changes wait for your next sign-in. [Check apply status and recover a configuration](desktop/saving.md).
- **Test changes** in Displays gives you 15 seconds to confirm. Wait to revert automatically.

## Maps

Choose **Apps & accounts → Maps** to select Apple Maps, Google Maps or **Ask on use** for Contacts, Calendar and Email. [Review what gets shared](desktop/portals.md#maps).
