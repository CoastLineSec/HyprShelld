# Settings basics

<a id="settings"></a>

[User guide](index.md) · [Getting Started](getting-started.md)

HyprShelld Settings is the control panel for the shell and its managed Hyprland
configuration. You do not need to understand its background services to change
normal preferences.

## Open Settings

Open **HyprShelld Settings** from an application launcher, or run:

```sh
hyprshelld-settings
```

Settings opens independently and can show desktop status while the shell is
stopped. To edit preferences backed by a shell service, start the shell from
your Hyprland session. Settings reconnects as each service becomes available.
See [Manage HyprShelld](managing.md).

You can open a known destination directly:

```sh
hyprshelld-settings --route settings.searchd
hyprshelld-settings --route settings.appearance.colors --anchor colors
hyprshelld-settings --route settings.wallpaper
hyprshelld-settings --route settings.frame
hyprshelld-settings --route settings.audio
hyprshelld-settings --route settings.bluetooth
hyprshelld-settings --route settings.screen-sharing
hyprshelld-settings --route settings.power
hyprshelld-settings --route settings.notifications
hyprshelld-settings --route settings.time
hyprshelld-settings --route settings.online-accounts
hyprshelld-settings --route settings.lock-login
```

These open Settings; they do not open a launcher, sample a color, or apply a
wallpaper. In Searchd's Full launcher, choose the **Settings** category to find
a destination by name.

## Search for a setting

Press **Ctrl+F** outside a text editor, or use the sidebar search box.
Use the arrow keys to select a result, **Enter** to open it and **Escape**
to clear the search. Try `autohide`, `saved credentials`, `keyboard layout`
or a full key such as `decoration.blur.variant`. A direct option link clears
old level and module filters and keeps the current draft. Search uses local
labels and option descriptions. It does not search the contents of accounts,
passwords, network names or preferences.

## Find the right page

Settings opens on **Home** with a preview of the desktop on this screen and
a fixed set of common tasks. A direct link still opens the requested page.
Use **Back** or **Alt+Left** to return. On narrow windows choose **Menu** to
show the sidebar. On wider windows it stays alongside the page.
Opening another page keeps the existing editors and their drafts available.
Some pages also have local tabs. At small window sizes, the Appearance and
Windows & Layout previews become compact so the controls remain reachable.

Select a group to expand it. The current page and the path above it show
where you are. An editor with an unsaved draft keeps its sidebar entry
visible even when you open a different group.

| Group | Start here for |
| --- | --- |
| Desktop & panels | Bar, Dock, Frame, Widgets, System tray, Notifications, Search & launcher |
| Appearance | Style, Colors, Wallpaper, Text & accessibility, Animations, Borders & spacing |
| Displays & sound | Displays, Brightness, Night Light, Audio |
| Input & devices | Input, Keyboard layouts, Device profiles, Shortcuts & Submaps, Bluetooth |
| Windows & workspaces | Windows & Layout, Workspaces, Rules |
| Network & sharing | Network, VPN, Hotspot, Usage, Screen sharing |
| Apps & accounts | Online Accounts, Files, Maps, Weather, Components |
| Privacy & security | Lock & Login, Authentication, Firewall, Saved share logins, Permissions |
| System | Power, Time, Desktop services, Environment, Advanced |

**All Hyprland options** opens the technical index at the end of the list.
The category filter **Changed** includes saved overrides and current edits.
Direct links use the same editors as the sidebar. For example, **Brightness**
opens the display controls and **Widgets** opens the widget list in Bar.

### Common tasks

| What you want to change | Where to go |
| --- | --- |
| Bar display, widget positions, size, shared borders, spacing and workspace-switcher appearance | **Bar** |
| Wi-Fi power, Ethernet, nearby and hidden Wi-Fi | **[Network](bar.md#join-or-switch-wi-fi-networks)** |
| Active Window monitor scope, title privacy and layout | **[Bar → Widget order](bar.md#show-the-active-window)** |
| Keep Awake duration, display sleep, automatic suspend and countdown | **[Bar → Widget order](bar.md#keep-the-desktop-awake)** |
| Night Light, sunset routine and scheduled dimming | **[Appearance → Night Light](appearance-automation.md#apply-the-sunset-routine)** and **[Bar → Widget order](bar.md#control-night-light)** |
| Keyboard Layout device, copies, appearance, Caps Lock and Num Lock badges | **[Bar → Widget order](bar.md#switch-keyboard-layouts)** |
| System Monitor [bar mini graphs](bar.md#show-mini-graphs-on-the-bar), [section order, visibility and independent copies](bar.md#arrange-system-monitor-sections), CPU sensors, per-CPU graphs, [memory, swap and pressure](bar.md#inspect-memory-usage), [storage drives and filesystems](bar.md#monitor-storage), [drive health and warnings](bar.md#check-drive-health), [hardware sensors](bar.md#monitor-hardware-sensors), [Top Applications](bar.md#monitor-top-applications), GPU selection, VM usage and refresh rate | **[Bar → Widget order](bar.md#monitor-cpu-and-memory)** |
| Media Player display, cover art, width and automatic hiding | **[Bar → Widget order](bar.md#customize-media-player)** |
| Play, pause, previous, next and stop keys | **[Hyprland → Shortcuts & Submaps](keyboard-shortcuts.md#use-the-media-keys)** |
| Graphical authorization and agent detection | **[Authentication](#check-graphical-authentication)** |
| Share picker and authentication prompt colors | **[Appearance](appearance.md#hyprland-dialogs)** |
| Screen sharing, screenshot tests and file dialog availability | **[Screen sharing](#check-screen-sharing-and-capture)** |
| Bluetooth adapters, visibility, pairing, trust, blocked devices, names and battery levels | **[Bluetooth](#choose-a-bluetooth-adapter)** |
| Display brightness | **Displays & sound → Brightness** |
| Battery health, charge limits, notifications, power profiles and session actions | **[Power](#choose-what-appears-in-the-power-menu)** |
| [Files startup, split views, sorting, search, previews and pinned shares](files.md#choose-how-files-opens) | **Apps & accounts → Files** |
| Passwords saved by Files for SMB servers and shares | **[Privacy & security → Saved share logins](#manage-saved-network-credentials)** |
| Auto-connect and forgetting a Wi-Fi profile | **[Network → Saved Wi-Fi networks](#manage-saved-wi-fi-networks)** |
| IP addresses, DNS servers, gateways and routes | **[Network → IP and DNS settings](#change-ip-addresses-dns-and-routes)** |
| Live traffic and optional 30-day usage history | **Network → Performance and usage** |
| Sharing an uplink or connecting a VPN | **Network → Wi-Fi hotspot** or **Network → VPN** |
| Firewall zones, incoming services and application permissions | **[Privacy & security → Firewall](#manage-the-firewall)** |
| Device names, hidden microphones or outputs, output limits, mono playback and sound cards | **[Audio](#customize-audio-devices)** |
| Show the dock and pin installed applications | **Dock** |
| Join the bar and optional dock around selected displays | **Frame** |
| Hide or show the latest active notification on the managed lock screen | **Lock & Login → Hide notifications on the lock screen** |
| Keep expired notifications in memory for this session | **Notifications → Session history** |
| Shared 12/24-hour format, region, 12-hour leading zero and AM/PM, and seconds | **Time** |
| Account sign-in, Calendar sharing, Email endpoint checks, WebDAV Files checks, secure retention and local removal | **[Online Accounts](online-accounts.md)** |
| Shared lock/login layout, manual/automatic locking, login appearance sharing and next-boot login selection | **Lock & Login** |
| Launcher mode, Favorites, file indexing, Web provider | **Desktop & panels → Search & launcher** |
| Images, folders, rotation, transitions, per-display wallpaper | **Wallpaper** |
| Light/dark mode, fonts, icons, schedules, Night Light, window visuals and animations | **Appearance** |
| Palette source, role overrides, color picker | **Appearance → Colors** |
| Global input behavior, gestures, and device diagnostics | **Input** |
| [Keyboard layouts, variants, preview and switching shortcuts](input.md#change-keyboard-layout-or-use-an-xkb-keymap) | **Input → Global → Keyboard layouts…** |
| [Connected keyboards and saved offline profiles](input.md#choose-a-keyboard) | **Input & devices → Device profiles → Choose keyboard…** |
| [Layouts, variants and shortcuts for one keyboard](input.md#customize-one-keyboard) | **Input & devices → Device profiles → Choose keyboard… → select a keyboard → Keyboard layouts…** |
| Output arrangement, scale, orientation | **Displays** |
| Tiling, focus, groups, resizing | **Windows & Layout** |
| Workspace behavior and workspace rules | **Workspaces** |
| Managed keyboard bindings and submaps | **Shortcuts & Submaps** |
| Window and layer rules | **Rules** |
| Rendering, capture, session-lock and compatibility controls | **Advanced** |
| Categorized Hyprland options, per-device profiles, environment, permissions | **All Hyprland options** |
| Built-in enablement and local widget packages | **Components** |

The Bar's **Workspaces** card changes how the switcher looks and responds.
The sidebar's **Workspaces** page changes compositor workspace behavior.

## Check graphical authentication

Open **Settings → Authentication** or run
`hyprshelld-settings --route settings.authentication`. Select **Refresh**
to repeat the checks. Opening the page never requests credentials, starts
an agent or changes authorization rules.

- **Polkit service** checks whether the system authority responds. An
  inactive authority can start on demand.
- **Graphical agent** looks for Hyprland's agent or an alternative among
  known processes and user services. Detection covers the whole account.
  Another login can be visible and a custom agent can go undetected.
- **Authentication helper** checks for the accessible Polkit helper socket
  or the legacy privileged helper executable.

Only a real request can confirm that a prompt reaches the current session.
HyprShelld leaves credential entry to the graphical agent. If a prompt
doesn't appear, see [authentication troubleshooting](troubleshooting.md#an-authentication-prompt-is-missing).
To change the appearance, see [Hyprland dialogs](appearance.md#hyprland-dialogs).

## Check screen sharing and capture

Open **Settings → Screen sharing** or search for **desktop portal**. To share
your screen with someone, start sharing in the calling application. The desktop
portal will handle source selection. End the share in the application that
started it.

Opening this page checks the desktop portal’s advertised features. **Refresh**
repeats those checks. Neither action takes a screenshot or starts sharing.
**Detected** means the Hyprland backend is running. Your portal preferences
decide which backend handles each request.

- **Test sharing** asks you to choose a source. Settings checks that the portal
  supplies a stream and a PipeWire connection, then immediately closes its
  session without recording or sending video. It does not test another app’s
  video playback.
- **Test capture** requests a real interactive screenshot. Hide sensitive
  windows first. Some providers may save the entire display. Approve the
  desktop prompt if asked, then drag to select a region. Settings shows the
  returned local file path. The file can be temporary and another capture may
  replace it. Copy the file somewhere permanent if you want to keep it.
- Use **Cancel** in the source picker or press Escape during region selection.
  Settings can also cancel a pending test. If the provider’s picker stays open,
  dismiss it there. Leaving the page or locking the desktop releases the test
  and clears the displayed result. A file already saved by the provider can
  remain on disk.

These tests use the same public desktop portal as other applications.
They keep your provider preferences and existing sharing sessions in place.
See [portal troubleshooting](troubleshooting.md#screen-sharing-or-capture-is-unavailable)
if a check fails.

## Choose what appears in the Power menu

Open **Settings → System → Power** or choose **Power settings** from the bar’s Power
menu. The menu opens preferences for the widget you clicked. You can show or
hide **Lock**, **Suspend**, **Hibernate**, **Log out**, **Restart** and **Shut down**
for each placement. Hibernate appears when the system reports support. If an
application temporarily blocks it, the Power menu shows the reason. Your
visibility preference is saved even when Hibernate is unavailable on a different
machine. When you open the page directly, use the placement selector to
choose among multiple Power widgets. On an upgraded bar, turn on **Enable
Power widget**. If the bar has no saved placement, choose **Add Power to the
bar**.

On a laptop with a controllable backlight, open **Displays & sound → Brightness**
from the sidebar or follow the link from **Power**. Move the **Display brightness**
slider to adjust the built-in screen. The percentage follows changes made
with the laptop’s brightness keys or from the Power menu. You can use the
slider in Settings even when the Power widget is disabled. On an existing
managed profile, you can [enable the laptop brightness keys](keyboard-shortcuts.md#use-the-display-brightness-keys)
from **Shortcuts & Submaps**.

**Power profile** applies to the whole computer, including when the Power
widget is disabled. Choose **Power Saver**, **Balanced** or **Performance**
from the modes your machine offers. The bar and frame show the same active
profile. If the provider refuses a change, the selector shows the reason.

On supported laptops, turn on **Battery charge limit** to use the battery’s
built-in charging policy. On a computer with multiple batteries, each switch
names the battery it controls. Settings shows the start or stop percentage
when UPower reports one.
Some firmware manages charging without reporting a percentage. You can turn
the switch off to return to the battery’s normal charging behavior. Your
system may ask you to authenticate before applying a change.

**Battery health** shows how much energy each battery can hold at full charge
alongside its original design capacity, both in watt-hours (Wh). The cycle
count appears when the battery reports it. You can see these details even if
the battery has no charge-limit switch or the Power widget is disabled.

**Low and critical battery notifications** is on by default. Turn it off here
to silence battery warnings across the shell. The setting works even with the
Power widget disabled. HyprShelld follows the warning level UPower reports
for the system battery or UPS. During a discharge it sends one low warning
and, if power drops further, one critical warning. Charging rearms the alerts.
Your desktop notification provider presents them.

**Confirm power actions** is on by default. Lock takes effect immediately. For
the other actions, the menu initially focuses **Cancel** so you can back out
before the action starts. Restart and Shut down check system permissions and
whether another application is blocking shutdown. Log out, Restart and Shut
down use hyprshutdown to ask open windows to close before the session ends.
If a restart or shutdown needs administrator authentication, the menu explains
why the action is unavailable. You can save your work, log out and use the
login screen’s power controls.

Suspend and Hibernate follow the saved **Lock & Login → Automatic locking**
settings. When both **Enable automatic locking** and **Lock before sleep** are
on, the Power menu waits for Hyprland to confirm the screen is locked before
requesting sleep. [Automatic locking](lock-login.md#choose-automatic-locking)

## Choose a Bluetooth adapter

Open **Settings → Bluetooth**. Use **Adapter** to choose a built-in radio
or a USB adapter, then use **Adapter power** to turn that adapter on or off.
Turning it off disconnects devices using that radio. Other adapters keep
their current power state.

**Automatic** selects the first available adapter in address order. Pick a
specific adapter to remember it across sessions. If you unplug it, the panel
shows which available adapter it is using. Plug the preferred adapter back
in to select it again. The [bar widget](bar.md#switch-bluetooth-adapters)
follows the same choice. Selecting an adapter leaves its power state alone.

To show a connected device count or battery percentages on the bar,
open **Settings → Bar → Widget order** and choose **Configure…** beside
Bluetooth. [Bluetooth widget appearance](bar.md#show-connected-devices-or-battery-percentages)

### Make this computer discoverable

To let another device find this computer, turn on the selected adapter
and choose **Make discoverable** in Settings or the bar widget. The button
shows the duration in minutes and seconds. Opening either view or scanning
for accessories leaves visibility unchanged.

**Discoverable** shows the time remaining. Choose **Stop** in either view
to hide this adapter early. Closing the panel leaves the Bluetooth service
in charge of the timer. If the shell cannot determine when visibility
started, it shows **Discoverable** without a countdown. You can still stop it.

The shell keeps the adapter’s existing timeout if it is between one second
and three minutes. For an unlimited or longer timeout, the panel explains
that starting discoverability will set the adapter’s timeout to three minutes.
This change also applies to future sessions. If the shell cannot confirm
a time limit, it will not start discoverability.

### Change this computer’s Bluetooth name

In **Settings → Bluetooth**, select the adapter, choose **Change name…**,
enter the name nearby devices should see and choose **Save name**.
Choose a name you are comfortable sharing. This changes only the selected
adapter’s Bluetooth name. Your computer’s hostname, other adapters and
paired accessories keep their names. Saving a name leaves visibility unchanged.

### Pair a new device

Turn on the selected adapter and put the accessory in pairing mode. Choose
**Pair a new device** in Bluetooth Settings or the bar widget. The scan stops
after 30 seconds. **Stop scan** ends it early and keeps the results available.
If the accessory is missing, put it back in pairing mode and choose **Scan again**.

Choose **Pair** beside the accessory. If two devices have the same name,
check the Bluetooth address below the name. Follow the prompt for your device.

- If both screens show a passkey, compare all six digits. Choose **Confirm**
  only if they match. Choose **Decline** if they differ.
- If a field appears, enter the passkey shown on the device or its PIN.
- If pairing a keyboard, type the displayed code on that keyboard and press Enter.

Keep the panel open until the accessory appears under **Paired devices**.
Choose **Connect** if it shows as disconnected. Closing the panel or
switching adapters cancels a pending request.

### Connect a paired device

With the adapter on, find your headphones, keyboard or other accessory under
**Paired devices** and choose **Connect**. The list shows the connection state
reported by Bluetooth. Choose **Disconnect** to end the connection and keep
the pairing for next time.

Each adapter has its own list. If a device is missing, select the adapter you
paired it with. If a connection fails, check that the device is awake and in
range, then try **Connect** again. The same controls are available from the
Bluetooth icon on the bar.

### Manage a paired device

Under **Paired devices**, the battery percentage appears beside the connection
state when the accessory reports a level through BlueZ. If two devices have
the same name, use the Bluetooth address below the name to tell them apart.

Choose **⋯** beside the device in Settings or the Bluetooth widget.

- **Trust device** lets the accessory use allowed Bluetooth services without
  asking for permission each time. Only grant trust to devices you recognize.
  **Revoke trust** removes this permission and keeps the device paired.
  The change applies immediately to the selected adapter. Check for
  **Trusted** or **Not trusted** in the editor. If BlueZ cannot report the
  current setting, the editor shows **Trust unavailable**.
- To change the name shown on this computer, edit **Device name** and choose
  **Rename**. Other applications that use the BlueZ alias can see the new name.
- To remove a pairing, choose **Forget device…**. Check the device address
  and adapter, then choose **Forget**. You’ll need to pair the device again
  to use it with that adapter. Choose **Cancel** to keep the pairing.

### Block or unblock a paired device

In **Settings → Bluetooth** or the bar widget, check the selected adapter.
Under **Paired devices**, choose **⋯** beside the accessory, then **Block
device…**. Check the device name, address and adapter before choosing **Block**.
**Cancel** keeps the current setting.

Blocking disconnects the device and prevents it from reconnecting on that
adapter. The pairing and trust setting stay intact. If you use the device to
type or move the pointer, have another way to control the computer ready.
The confirmation warns you when it detects a connected keyboard or mouse.

To allow connections again, find the device marked **Blocked** and choose
**⋯ → Unblock device…**, then **Unblock**. Choose **Connect** if needed.

## Manage saved network credentials

Open **Settings → Privacy & security → Saved share logins**. Each entry
shows the SMB location, account, optional domain and storage lifetime.
Choose **Refresh** after changing a sign-in elsewhere or unlocking
the keyring.

- **Update password…** replaces the saved password for the selected entry.
  Enter the current server password and choose **Update**. This leaves
  the password on the server unchanged.
- **Forget…** removes that entry after confirmation. Other shares,
  accounts and lifetimes are independent.

These changes take effect at the next sign-in. To end an active connection,
unmount it in **Files → Devices** after finishing transfers.

[Files](files.md#remember-a-network-sign-in) uses the desktop Secret Service,
including platformd-secretd when selected. Passwords are keyring secrets.
Locations, usernames, domains and lifetimes are searchable keyring metadata.
The session option needs a separate temporary collection. With
platformd-secretd, it clears when the last eligible login ends or the
daemon restarts. If your keyring lacks one collection, you can still
manage entries in the other available collection.

This page lists only SMB sign-ins saved by Files. Manage cloud services
in [Online Accounts](online-accounts.md) and Wi-Fi profiles below.

## Manage saved Wi-Fi networks

Open **Network → Saved Wi-Fi networks** to see profiles your network service
manages, including networks out of range. Turn **Auto-connect** off to keep
the saved profile and connect manually. To remove the profile, choose **Forget…**
and confirm **Forget network**. Check the network name before confirming,
especially when it is the connection you are using. For a protected network,
you may need to enter its password the next time you join.

iwd shares its saved profiles across its Wi-Fi adapters. If NetworkManager
controls one of those adapters, Settings leaves the shared iwd store alone
and offers the profiles exposed by NetworkManager.

For a new work or school network, choose the network and enter the authentication
method, server name and CA certificate supplied by your administrator. For a
guest network that needs a browser login, choose **Sign in to network**.
[Enterprise Wi-Fi and browser sign-in](bar.md#join-or-switch-wi-fi-networks)

## Change IP addresses, DNS and routes

1. Open **Settings → Network → IP and DNS settings**. Choose the connected Wi-Fi or Ethernet interface. The page shows which connection the change affects.
2. Choose **IPv4** or **IPv6**. Leave addressing automatic to use the network’s configuration, or choose manual and enter an address with a prefix such as `192.0.2.20/24`. You can also change DNS servers, the gateway, or individual routes. A route can include a gateway and metric, for example `198.51.100.0/24 via 192.0.2.1 metric 50`.
3. Select **Review changes** to compare the saved and proposed values. Choose **Try these settings** and authorize the change. Check a resource that matters to you, such as a local server or a website by name.
4. Select **Keep settings** while the countdown is running to save the change. You can revert immediately or let the timer restore the previous configuration. Closing Settings also lets the timer expire.

With NetworkManager, changes apply to the selected active profile. The native editor requires Python 3 and systemd-networkd 262 or later. It creates a profile for the Ethernet interface or for the Wi-Fi interface and connected network name, preserving the original administrator profile. The editor explains when a configuration needs its original tool.

Enter a DNS search domain such as `example.org` to resolve short names on
that network, or a routing domain such as `~example.org` to send queries
for that domain to the link's DNS servers. NetworkManager keeps these lists
per address family. The native editor applies them to the whole link.

## Share a connection or connect a VPN

Open **Network → Wi-Fi hotspot**, choose an AP-capable radio and an IPv4 uplink, then enter a network name and password. Review which connection the radio will leave before starting. Hotspot clients can use the shared uplink. DHCP, client isolation and filtering are scoped to the hotspot. Stop sharing from Settings or the Network popout.

Open **Network → VPN** to connect or disconnect a saved NetworkManager VPN or WireGuard profile. To add a WireGuard tunnel, choose your provider, enter a display name and select its configuration file. The importer accepts plain WireGuard interface and peer settings. Configurations containing shell hooks or custom routing tables require their provider's native tool. Saved tunnels are also available in the Network popout.

## See network traffic and usage

Open **Network → Performance and usage** to see receive and send rates for the active interface, or select a different measured interface. Live charts and numeric rates use the optional hyprhwmon service. When a virtual interface has no sample, select its physical uplink to see traffic there.

Enable **Record network usage** to retain up to 30 days of daily, per-interface byte totals during the shell session. The recorder keeps running when you close Settings. Days with partial coverage show the measured interval. Old totals expire daily, even after recording is disabled. If the shell was offline, expiration resumes in the next shell session. Turn off recording to stop collecting, or choose **Clear usage history…** to delete the stored totals. The Network widget has independent options for the live graph and recorded usage.

## Manage the firewall

Open **Network → Firewall** to see the zones on this computer. A zone groups
the rules for connections assigned to it. The default zone covers connections
without a specific assignment. Choose a zone to view its interfaces, sources
and incoming services. If firewalld requires administrator access, select
**Unlock firewall settings**.

**HyprShelld Desktop** is an optional starting point for a personal computer.
It permits normal outgoing connections and replies. Its only initial named
incoming service is the DHCPv6 client, which helps configure IPv6 networking.
Applications can go online without prompting you.

- To allow a service such as KDE Connect, choose the zone, filter the list by
  name, select `kdeconnect` and click **Allow service**. Select **Remove** to revoke that
  zone's exception. Both actions update the live and saved rules. The row
  shows whether the exception is allowed now and whether it is saved. Choose
  **Save rule** to keep a temporary exception in the saved policy. Custom
  ports and other firewall policies can also
  affect whether a connection is allowed.
- To use a different default, choose a zone, select **Use as default**, review
  the scope and select **Apply default**. This reloads firewalld and can
  discard temporary rules. Check access you rely on, such as SSH, before
  switching. You can restore the previous default the same way.

### Incoming application connections

Enable **Manage incoming app connections** to receive one request when an eligible application, launched from HyprShelld, opens a new network-facing TCP listener. **Allow** remembers the application for this firewalld zone. **Deny** keeps the existing block and remembers the choice. **Review requests here without pop-ups** collects requests in Settings. Review or remove saved decisions here when the app's access should change.

Several networks can use the same firewalld zone. Give your home network its own zone if its permissions should differ from public Wi-Fi. The broker supports the HyprShelld, home, work and public zones with compatible firewall policies. The app exception follows the running application. Another program that later occupies the same port needs its own decision. Loopback listeners and ordinary outgoing connections stay quiet. Desktop entries with a custom activation mechanism, applications started outside the shell, and UDP services use the zone's existing service rules.

## Try a bar widget popout

In **Bar → Desktop preview**, choose **Bar only**, **Bar and dock**, or
**Connected frame**, then click **Sample widget**. On a standalone bar, the
panel grows from the button and opens a gap. In **Bar and dock**, choose
**Maximized** and move the pointer to an auto-hidden dock’s edge while the
panel is open. If the dock reaches the panel, the panel makes room for it.
In the connected frame, the
center widget stays joined to the bar’s rail. A widget at either end also
joins the adjacent rail.
Click the button again to reverse the motion, or press Escape to close it.

In the connected-frame preview, choose **Preview widget position** and open
**Sample widget**. Select **Preview notification** below the preview. A banner
arriving at an open side widget grows directly underneath it along the same
rail. Close the widget first to see the banner move up into its corner, or
select **Hide notification** to leave the widget open. With a center widget
or an empty frame, the banner uses the end of the bar (top-right for a top bar).

Choose **Current layout** to follow the desktop configuration again. The menu
only changes the preview. The sample is available on displays with a bar.

## Show the dock

Open **Dock** and turn on **Show dock**. A centered dock appears at the bottom
of all displays by default. Click its Settings icon to open this application. The preview
shows how the dock fits the current layout. Turn the switch off or choose
**Reset** to hide the dock and return its reserved space to windows. The dock
starts off in new profiles. Upgrades preserve a saved dock choice.

### Choose the standalone dock display

In **Dock → Standalone dock display**, choose **All displays** or a monitor
by its connector name. The Settings preview follows the screen containing
the Settings window. Displays without a dock regain the space it reserved.
If you disconnect the chosen monitor, the dock waits for it and returns
when you reconnect it. **Reset** restores **All displays**.

The bar has its own display selector. With **Connected frame** enabled,
each framed display includes the dock when **Show dock** is on. Other displays
follow the standalone assignments. Turning the frame off restores those
assignments everywhere.

### Place the dock and bar

Choose **Top**, **Bottom**, **Left** or **Right** in **Dock → Standalone dock edge**.
Use **Bar → Standalone bar edge** for the bar. On framed displays, use
**Frame → Bar edge in frame** and **Dock edge in frame**. Both layouts start
with the bar at the top and the dock at the bottom. Each selector has its own Reset.

Each edge can host one component per monitor. If the bar already uses an edge,
the dock selector shows the occupied edge and the reason it is unavailable.
With **All displays**, the choice must work on every affected display.
Moving a bar, enabling a dock or changing a display assignment can also cause
a conflict. Settings keeps the saved layout and explains which choice to change.

Hyprland’s optional shared window-gap setting uses one top gap of zero across monitors. Bar and dock reservations follow their selected edges on each monitor.

A horizontal dock shows Settings, then pins and running apps from left to right.
A vertical dock uses the same order from top to bottom. Right-click a running
app to pin it. Its menu opens toward the desktop. The preview follows the
display containing Settings.

### Dock visibility

**Dock → Dock visibility** applies to standalone and framed docks.

- **Always visible** reserves space at the chosen edge. This is the default.
- **Auto-hide** reveals the dock when the pointer reaches its edge.
- **Hide on overlap** keeps the dock visible until a window on that monitor
  overlaps its edge. Move the pointer there to reveal the dock over the window.

On ordinary workspaces both hiding modes let windows use the dock's space. With a maximized window, the dock stretches from end to end on its selected edge. Its icons stay centered. **Auto-hide** and **Hide on overlap** reveal the dock when you move to that edge. The maximized window shrinks by the space the dock needs, then grows back when the dock hides. An open app menu keeps it visible. The **Maximized** switch in the Dock or Frame preview demonstrates the change.

A true fullscreen window takes over its display. Other displays keep their own layout.

### Change dock icon size

In **Dock**, drag **Icon size** to preview sizes from 24 to 96 logical pixels.
Release to resize the icons, their click targets and the space reserved for
each visible dock. The connected frame follows the new dock size.
You can preview a size with the dock hidden. With the slider focused, use
the arrow keys for one-pixel changes or **Home** and **End** for the limits.
Choose **Reset** beside the slider to restore 42 logical pixels.

### Change the gap between dock items

In **Dock**, drag **Spacing between dock items** to preview a gap from 0 to
32 logical pixels. Release to apply it on every display. **Reset** beside
the slider restores the 8-pixel gap. Icon size, outer padding and the space
reserved for the dock stay the same. A dock with a single icon keeps its
size at every spacing value.

### Pin a running application

Open an app. Its icon appears in the running section of each visible dock. Right-click the icon and choose **Pin to Dock**. The icon moves
beside your saved launchers and stays there when you close its last window.
Click it later to launch the app again.

Right-click a pin and choose **Unpin from Dock** to remove the saved
launcher. If the app still has a window open, it stays in the running
section until that window closes. Windows from the same app share an icon.
Click a running icon to focus its window, or click again to cycle through
its windows. A running app needs a matching installed desktop entry to be
pinned. You can still focus an app whose entry cannot be identified.

### Organize pinned applications

To reorder apps on the dock, press and hold a saved launcher for half a
second, then drag it over another saved launcher. The neighboring icons show
where it will land. Hold near the end of a crowded dock to scroll to more
pins. Release over a saved launcher to apply the order on every display.
Press **Escape** or release outside the dock to cancel. To reorder a running
app, pin it first.

In **Settings → Dock → Pinned applications**, choose **Add an application**
to pin an installed app directly. Use **Earlier** or **Later** on
its row to change the order. Select its name to replace it in place, or
choose **Unpin** to remove it. Settings always occupies the first position.

You can keep up to 64 saved apps. Scroll along the dock or use the mouse wheel
to reach icons that extend past the available space. The dock reserves the
same space along its edge as apps come and go. Your pin order survives
Dockd restarts and switching between the standalone dock and the connected
frame. Launcher favorites are managed separately.

## Connect the frame

Open **Frame** and turn on **Connected frame**. The preview and desktop update
as soon as the choice is saved. On each framed display, the bar joins its selected edge. If **Dock → Show dock** is on, the dock joins its own selected rail.
With the dock off, a slim rail leaves more room for windows.

In **Connected frame display**, keep **All displays** or choose one named
monitor. Other monitors follow your standalone bar and dock selections.
Move Settings between monitors to preview each layout. If the chosen monitor
disconnects, its frame returns when you reconnect it. **Reset** beside the
display selector restores **All displays**. You can choose a monitor before
turning the frame on.

Use **Rail thickness** to set the width from 2 to 100 logical pixels. The
preview on a framed display follows the slider. Release it to apply the new width
to all visible frames, or use the arrow keys to adjust one pixel at a time. If the rail
is thicker than the bar, it extends inward beyond the bar. A visible dock follows its selected rail.

Use **Inner corner radius** to shape the four corners of the desktop opening.
Choose 0 for square corners or increase it up to 100 logical pixels. The
curve fits the space available on each display. Tiled windows keep their
position and size while you adjust it.

Each dimension has its own **Reset**. Rail thickness returns to 16 pixels
and inner corner radius to 23. Reset beside **Connected frame** switches
the frame off and restores your bar placement and dock visibility. Turning
the frame back on uses both saved dimensions.

## Hyprland configuration

**All Hyprland options** opens a hub for the compositor pages and the categorized option
catalog. Its categories are **Appearance & Motion**, **Input & Gestures**,
**Windows & Layouts**, **Shortcuts & Submaps**, **System & Compatibility**, and
**Session & Security**, with search and module filters. See
[Configure Hyprland](hyprland.md) for the category map, value formats, limits,
and save workflow.

The hub also opens three dedicated editors:

- [Per-device Input](input.md#editable-per-device-profiles) opens saved device profiles. **Input → Devices** is instead
  a read-only observation of devices reported by the current session.
- [Environment](environment.md) edits ordered environment records. Existing processes keep
  their environment; the UWSM publication target is not available.
- [Permissions](permissions.md) edits ordered rules for request classes and
  allow, deny, or ask decisions. Matching uses a regular expression; keyboard
  names and plugin paths have different meanings from application binaries.
  Enforcement is a separate setting.

Environment and Permissions provide add, edit, remove, reorder, discard,
reset, and conflict handling for their ordered records. Review and save the
complete draft rather than editing the generated Lua directly.

Changes to device profiles, bindings/submaps, environment, and permissions
need the next sign-in after successful preparation. They do not change those
parts of the running session immediately.

Compositor management is a separate, explicit choice. Read the
[takeover warning](getting-started.md#before-managing-hyprland) first.
The hub never imports your existing Lua configuration.

## Understand previews

Bar and window-layout previews are illustrations. They show how controls relate,
not a live capture or a guarantee of exact compositor rendering. Some advanced
values are described in text without being simulated.

Displays reads the actual connected-output layout. Wallpaper previews show the
selected image, but a preview alone does not mean that image is active.
Colors likewise lets you preview a palette before saving it.

## Save changes

Not every page uses the same save behavior. Follow the action and status shown
on the card you are editing:

| Kind of change | What to expect |
| --- | --- |
| Bar placement, height and workspace-switcher preferences | Placement saves when selected. Releasing the height slider saves its value. Workspace preferences save automatically. |
| Time formatting and **Show seconds** | Saved automatically from the same Time page; each Reset affects only its named preferences. |
| Preferences with a **Save** action | Remain a local draft until that action succeeds. A preview is not a save. |
| Managed compositor **Save & apply** | Saves the draft, then attempts to activate reloadable changes and prepare other changes for next sign-in. |
| **Save Category**, **Save Shortcuts**, and **Save permissions** | Also attempt apply after saving; a failed apply keeps the saved choices available for retry. |
| **Test changes** in Displays | Tests the layout for 15 seconds. Choose **Keep changes**, or **Revert now**; an unconfirmed test rolls back. |

A successful save and a successful activation are different results. Read the
status before assuming the desktop changed:

- **Verified reload** means the reloadable configuration was checked in the
  current session.
- **Staged** means some settings have been prepared for the next normal
  sign-in, not that the whole configuration is already active.
- **Observed at startup** means the staged configuration was seen at startup;
  it is not a fresh verification of every physical behavior.

HyprShelld does not sign you out or restart Hyprland automatically. Later
changes can replace a staged configuration. Display tests wait until the
complete baseline is current; see [Displays](displays.md).

## Drafts, conflicts, and reset

A sidebar **Unsaved** badge marks a retained local draft on pages that report
one. **Review** means a newer saved configuration conflicts with that draft.
Moving to another page does not submit it; do not rely on an unsaved draft
surviving closing Settings.

If another Settings window or a synchronized setting changes the saved
configuration, read the warning before continuing. **Load current settings**
replaces the affected draft with saved values. Some editors also let you keep
a draft for review; that is not an automatic merge or permission to overwrite
a newer configuration blindly.

**Discard draft** or **Discard changes** returns that page to saved values.
Reset affects the group named by its button or confirmation, not the whole
desktop. On draft-based compositor pages, reset prepares defaults for a later
save; the Bar's immediate controls save their reset directly. Wallpaper reset
has a separate confirmation. Read the relevant feature guide before resetting.

## Disabled and unavailable controls

A disabled built-in component keeps its saved choices. Enable it from
**Components** to use its feature controls again.

A dependent control can be dimmed because its parent feature is off. Its saved
value can remain available for when you turn that feature on again. This is
different from a service error or invalid draft.

Synchronized window borders and gaps are read-only in Appearance while they
follow the Bar's shared settings. Use **Override window borders** or
**Override window spacing** only when you want the compositor values to differ.

For a missing service, read-only configuration, or validation error, see
[Troubleshooting](troubleshooting.md#when-settings-cannot-be-saved).
Do not work around an unavailable control by editing a service-owned JSON file.

## Desktop health and recovery

Select the status at the bottom of the sidebar to open **Desktop services**.
It lists the nine core services and their current states. While the shell is
running, you can stop a service, start a stopped service, or restart a running
one. A persistent failure also has a **Restart** action in the health warning.
The warning clears once the service is running again.

**Retry apply** retries a saved compositor configuration. **Restore last
working configuration** is broader: after confirmation, it can replace pending
settings across compositor pages, not only the page where you opened it.
It does not undo first-time takeover or restore your pre-HyprShelld entrypoint.

Read [configuration recovery](troubleshooting.md#configuration-recovery-messages)
before using a recovery action.

## Related guides

[Bar](bar.md) · [Time](time.md) · [Search & launcher](launcher.md) · [Components](components.md) ·
[Displays](displays.md) · [Manage HyprShelld](managing.md)

## Change the bar height

See [Bar height](bar.md#change-the-bar-height).

## Customize the workspace switcher

See [Workspace switcher preferences](bar.md#customize-the-workspace-switcher).

## When settings cannot be saved

See [Unavailable and read-only settings](troubleshooting.md#when-settings-cannot-be-saved).

## Configuration recovery messages

See [Recovery messages and saved files](troubleshooting.md#configuration-recovery-messages).

## Customize audio devices

Open **Settings → Audio**, or search for **Audio** in the launcher. The page
identifies the connected sound server and separates outputs from microphones.

![Audio settings showing a renamed speaker, separate output limits, the default microphone and a duplex sound card](assets/guides/audio-settings.png)

- **Rename** a device to use a familiar name such as *Desk speakers*. The
  editor shows its original name. Clear the custom name to restore it. The new
  label appears in HyprShelld's device menus.
- **Hide** removes a device from the shell's pickers. Its audio keeps working.
  Expand **Hidden** in Settings to restore it. **Show virtual devices** controls
  the visibility of software endpoints, including bridges. It starts enabled.
- Each output has its own **Maximum volume**, from 100% to 200% in five-point
  steps. The bar slider and desktop volume keys follow the selected output’s
  limit. Other mixers can still set levels independently. Microphone gain and
  per-application playback controls have their own ranges.
- **Mono audio** mixes the left and right channels on supported ALSA and
  Bluetooth outputs. The control shows its availability for the connected
  server. Virtual outputs, encoded passthrough and direct JACK playback may
  bypass the hardware mix.
- **Disable** switches an entire sound card to its off profile, including
  its inputs. Confirm the change in the dialog. Use **Enable** to restore
  the previous output profile when available. These controls appear for
  cards that offer suitable profiles.

The desktop controls use the PulseAudio protocol. They work with native
PulseAudio and with PipeWire running `pipewire-pulse`. A standalone JACK
server can expose a desktop output and input using a PulseAudio JACK bridge
or a PipeWire JACK tunnel. HyprShelld can control the endpoints and playback
streams that the connected server exposes. Use a JACK patchbay for direct
JACK client routing. [JACK bridge documentation](https://jackaudio.org/faq/pulseaudio_and_jack.html) · [PipeWire JACK tunnel](https://docs.pipewire.org/page_module_jack_tunnel.html)

## Maps

Search for **Maps** in the launcher or open **Settings → Apps & accounts → Maps**. Choose **Apple Maps** or **Google Maps**. Select **Ask
on use** to clear a saved preference. The choice applies to all open Contacts,
Calendar and Email windows for your desktop user.

On your first **View map** or **Directions** action, review the destination and
choose a service. Leave **Remember across HyprShelld** selected to save the
choice. Clear it to use the service once. **Cancel** leaves the preference
unchanged. If saving fails, you can still choose **Open once**.

Opening a card or event makes no map request. **Copy** uses the clipboard.
Opening a map passes the destination to your default web browser. The browser
and provider may remember it. Check the destination for apartment numbers or
entry instructions before sharing it. Directions omit your starting location.
Your browser may separately ask to use your location. The offline time-zone
map and location permissions are independent of this choice.
