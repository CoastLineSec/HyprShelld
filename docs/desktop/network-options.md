# IP addresses, VPN and hotspot

[User guide](../index.md) · [Settings](../settings.md)

## Change IP addresses, DNS and routes

1. Open **Settings → Network & sharing → Network → IP and DNS settings**. Choose the connected Wi-Fi or Ethernet interface. The page shows which connection the change affects.
2. Choose **IPv4** or **IPv6**. Leave addressing automatic to use the network’s configuration, or choose manual and enter an address with a prefix such as `192.0.2.20/24`. You can also change DNS servers, the gateway, or individual routes. A route can include a gateway and metric, for example `198.51.100.0/24 via 192.0.2.1 metric 50`.
3. Select **Review changes** to compare the saved and proposed values. Choose **Try these settings** and authorize the change. Check a resource that matters to you, such as a local server or a website by name.
4. Select **Keep settings** while the countdown is running to save the change. You can revert immediately or let the timer restore the previous configuration. Closing Settings also lets the timer expire.

With NetworkManager, changes apply to the selected active profile. The native editor requires Python 3 and systemd-networkd 262 or later. It creates a profile for the Ethernet interface or for the Wi-Fi interface and connected network name, preserving the original administrator profile. The editor explains when a configuration needs its original tool.

Enter a DNS search domain such as `example.org` to resolve short names on
that network, or a routing domain such as `~example.org` to send queries
for that domain to the link's DNS servers. NetworkManager keeps these lists
per address family. The native editor applies them to the whole link.

## Share a connection or connect a VPN

Open **Network & sharing → Hotspot**, choose an AP-capable radio and an IPv4 uplink, then enter a network name and password. Review which connection the radio will leave before starting. Hotspot clients can use the shared uplink. DHCP, client isolation and filtering are scoped to the hotspot. Stop sharing from Settings or the Network popout.

Open **Network & sharing → VPN** to connect or disconnect a saved NetworkManager VPN or WireGuard profile. To add a WireGuard tunnel, choose your provider, enter a display name and select its configuration file. The importer accepts plain WireGuard interface and peer settings. Configurations containing shell hooks or custom routing tables require their provider's native tool. Saved tunnels are also available in the Network popout.

[Connect to a network](network.md) · [Check firewall rules](firewall.md)
