# Connect to a network

[User guide](../index.md) · [Settings](../settings.md)

Open **Settings → Network & sharing → Network** or choose **Network** on the bar. **Disconnected** means the service found no active link. **Network status unavailable** means the shell could not read a supported network service.

## Join or switch Wi-Fi networks

1. Choose an adapter, enable Wi-Fi and select **Scan**. NetworkManager controls all Wi-Fi radios together. Standalone iwd controls each radio separately. A physical Wi-Fi switch can block both.
2. Select a network. Open and saved networks connect directly. For a new personal network, enter its password and choose **Connect**. **Cancel** stops a pending request.
3. Allow time for an IP address. If **Sign in to network** appears, complete the guest login in your browser. To leave, select another network or **Connected · Disconnect**.

For a **hidden network**, choose **Join hidden network…** and enter its exact name, including spaces. In NetworkManager select **Personal** or **Open**. Leave the password blank to reuse a saved personal profile. On first connection standalone iwd detects the security type. It can join an open network with that name. A supplied password goes only to a protected match on that adapter.

For **work or school**, choose **PEAP · MSCHAPv2** or **TTLS · PAP** and enter the exact server name and CA certificate from your administrator. NetworkManager saves a profile for your account. Standalone iwd saves server trust for the computer and requests your credentials as needed. Forget the profile to change that trust.

For **Ethernet**, select the interface and check the cable status before choosing Connect or Disconnect.

## Manage saved Wi-Fi networks

In **Network → Saved Wi-Fi networks**, turn off **Auto-connect** to keep a profile for manual use. **Forget… → Forget network** removes it. Check the name first, especially if you're using it now. You may need the password again.

Standalone iwd shares profiles across adapters. When NetworkManager controls one of them, Settings offers NetworkManager profiles and leaves the shared iwd store alone.

[Change an IP address, share a connection or set up a VPN](network-options.md)

## See network traffic and usage

Open **Network & sharing → Usage**. Live charts and rates need the optional hyprhwmon service. Check the physical uplink if a virtual interface has no readings.

**Record network usage** keeps up to 30 days of daily totals per interface. Closing Settings leaves recording active during the shell session. A partial day shows its measured interval. Turn recording off to stop collecting. **Clear usage history…** deletes stored totals. In the Network widget you can show the graph and recorded usage separately.

[Manage incoming connections or saved share passwords](firewall.md)
