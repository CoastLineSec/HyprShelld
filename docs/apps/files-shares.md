# Connect to a home server or removable drive

[User guide](../index.md) · [Files](../files.md)

## Find your NAS

Choose **Network** in the sidebar to discover nearby SMB servers by name.
Select a server to see its advertised shares. Select the share you want and
choose **Connect**. If a server does not advertise, enter its host name,
address or a location such as `smb://storage/photos`. The system needs
GVfs and its SMB backend for browsing. A mounted share must provide a
local path through the desktop's mount service.

Select a share, or type its full SMB address, then choose **Pin to sidebar**
and give it a name. A shortcut stores only its name and share address.
Click it to connect. If the server is offline, choose **Retry** when it is
available. Files never opens a connection just to display a shortcut.

Use **…** beside the shortcut to rename or remove it. You can also manage
shortcuts in **Files settings → Pinned shares**. Removing one leaves the
connection and saved sign-in alone. Unmounting the share or forgetting its
password keeps the shortcut.

## Safely remove a drive

Choose **Storage devices** to see volumes and mounts. Select a volume to mount,
unlock or open it. Finish active transfers before choosing **Unmount** or
**Eject**. Available actions depend on the device and installed services.
If the device is busy, close files using it and try again.

## Remember a network sign-in

Check the SMB server and share in the prompt before entering credentials.
If a server asks for an account just to show its shares, that sign-in is
separate from the sign-in for a particular share.

| Choice | What happens after a successful sign-in |
|---|---|
| **Never remember** | The default. Files leaves the keyring unchanged. |
| **Remember until logout** | Files uses the session collection of your desktop keyring. The keyring may clear it earlier if it restarts. |
| **Remember permanently** | Files uses the default persistent collection until you update or forget the entry. |

The next time this location asks for credentials, select a saved account
and choose **Connect**, or choose **Enter a password**. Discovery alone
does not submit a password. Different host names, ports and shares have
separate entries. Saving again with the same location, username, domain
and lifetime updates that entry. Changing the lifetime leaves the other
entry in place. **Never remember** leaves any previous entries intact.

Guest access and device unlock prompts do not offer these choices. If
the keyring is locked or unavailable, enter your password for this
connection. Files will report a failed save and will not switch a
session choice to permanent storage. If the share was already mounted,
reopening it may not require another sign-in.

Open **Saved share logins** under **Pinned shares** in Files settings or
from **Network**. Both links open the same
[sign-in manager](../desktop/firewall.md#manage-saved-network-credentials) under
**Privacy & security**. You can update or forget a saved login without
removing a pinned share. Wi-Fi profiles have their own **Saved Wi-Fi
networks** list.
