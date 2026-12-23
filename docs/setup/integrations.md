# What each feature needs

[User guide](../index.md) · [Installation](../installation.md) · [Arch recipe](../../packaging/arch/PKGBUILD.in)

Check the row for the feature you need. The recipe lists required packages
under `depends` and optional ones under `optdepends`.

## Desktop and devices

| Feature | What to check |
| --- | --- |
| [Audio](../desktop/audio.md) | PipeWire with `pipewire-pulse`, or a working PulseAudio server. JACK endpoints need a bridge. Lock controls can also use WirePlumber's `wpctl`. |
| [Bluetooth](../desktop/bluetooth.md) | `bluez` and a running `bluetooth.service`. |
| [Power](../desktop/power.md) | UPower for battery information, `power-profiles-daemon` for supported profiles. |
| [Screen sharing](../desktop/portals.md) | Hyprland desktop portal, PipeWire and its session manager. The GTK portal covers file dialogs. Region capture uses `grim` and `slurp`. |
| [Time](../time.md) | `tzdata` and the [time zone data](../../data/timezones/README.md). GeoClue with permission for automatic zones and solar schedules. GNOME desktop schemas and dconf for sharing hour format. |
| [Files](../files.md) | GVfs and `gvfs-smb` for network shares, FFmpeg for thumbnails, `xdg-terminal-exec` to open a terminal. Secret Folder also uses `udisks2` and `e2fsprogs`. |
| [Writing](../notepadd.md) | A spelling dictionary for Enchant such as Hunspell with `hunspell-en_us`. CUPS for local printer queues. |
| [Online Accounts](../online-accounts.md) | A persistent Secret Service keyring. Check browser registration and provider requirements before signing in. |

## System Monitor

Install `hyprhwmon` with protocol 2 support and start it for your user.

```sh
systemctl --user start hyprhwmon.service
```

If a panel is empty, check both the installed collector and the running
service. Network connections work without this service.

| Panel | Check |
| --- | --- |
| [Memory](../desktop/monitor.md) | `hyprhwmon memory --json` and the system's memory pressure readings. |
| [Storage](../desktop/storage.md) | `hyprhwmon disk --json` and `hyprhwmon mounts --json`. Drive health uses cached UDisks2 SMART data. |
| [Graphics](../desktop/gpu.md) | `hyprhwmon gpu --json`. NVIDIA uses `nvidia-utils`. Intel needs readable DRM client counters. |
| [Virtual machines](../desktop/gpu.md) | Check `hyprhwmon --help` for the optional `vms` command first. If supported, run `hyprhwmon vms --json` for readable libvirt or QEMU scopes. |

## Networking

Use [NetworkManager or standalone iwd](../desktop/network.md) for Wi-Fi.
Hotspots and tunnels use Python with PyGObject. NetworkManager sharing uses
dnsmasq. Native hotspots use iwd, systemd-networkd, iw and nftables. Native
WireGuard management also needs ACL tools.

[Firewall controls](../desktop/firewall.md) require running firewalld.
Application prompts additionally use nftables, cgroup v2, iproute2,
Python D-Bus and PyGObject.

## Authentication

The shell checks for an existing graphical agent before requesting
hyprpolkitagent. Keep one agent per session. If you manage your own, you
can disable the startup check with
`systemctl --user mask hyprshelld-auth-agent.service`. Use `unmask` in
place of `mask` to restore the check for the next start. Neither command
stops an active agent. [Check authentication](../desktop/portals.md#check-graphical-authentication)
