# Firewall and saved share logins

[User guide](../index.md) · [Settings](../settings.md)

## Manage the firewall

Open **Settings → Privacy & security → Firewall** to see the zones on this computer. A zone groups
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

[Files](../files.md#remember-a-network-sign-in) uses the desktop Secret Service,
including platformd-secretd when selected. Passwords are keyring secrets.
Locations, usernames, domains and lifetimes are searchable keyring metadata.
The session option needs a separate temporary collection. With
platformd-secretd, it clears when the last eligible login ends or the
daemon restarts. If your keyring lacks one collection, you can still
manage entries in the other available collection.

This page lists only SMB sign-ins saved by Files. Manage cloud services
in [Online Accounts](../online-accounts.md) and [Wi-Fi profiles](network.md#manage-saved-wi-fi-networks) in Network.
