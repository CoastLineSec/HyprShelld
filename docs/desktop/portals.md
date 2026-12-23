# Screen sharing, prompts and maps

[User guide](../index.md) · [Settings](../settings.md)

## Check screen sharing and capture

Open **Settings → Network & sharing → Screen sharing**. **Refresh** checks what the desktop portal offers. **Detected** means the Hyprland backend is running. Your portal preferences decide which backend answers each request.

| Try | What happens |
| --- | --- |
| **Test sharing** | Pick a source. Settings checks the stream and PipeWire connection, then closes the test session without recording or sending video. |
| **Test capture** | Hide sensitive windows first. This takes a real screenshot and a provider may save the entire display. Approve the prompt and drag to select a region. Copy the file from the displayed path to keep it. |
| **Cancel** | Dismiss the picker or press **Esc** during selection. Leaving the page or locking the desktop clears the displayed result. A file already saved can remain on disk. |

Start and stop an actual share in the calling application. If a picker never appears, see [Troubleshooting](../troubleshooting.md).

## See who is capturing your screen

[Add **Privacy Indicator** to your bar](../bar.md#build-your-bar). A gray monitor turns amber and gains a dot during capture. Click it for a live list of receiving apps. An OBS Studio preview can appear here even when you aren't recording. Stop sharing in the app that started it.

- **App unavailable** means the desktop reported capture without identifying a recipient. A browser may appear under its own name for a tab's share.
- **Status unavailable** means monitoring is incomplete. Check the portal and PipeWire connection above. A direct capture already running when the bar starts may be missed if it bypasses PipeWire.
- Under **Desktop & panels → Widgets**, choose **Configure…**. Turn off **Show idle icons** to hide the monitor between captures. Choose **Idle color** and **Capture color** independently, then **Save**. Theme colors follow your palette. High contrast takes precedence.

The widget reads live status and app labels. It keeps no capture history and never reads the shared image.

## Check graphical authentication

Open **Settings → Privacy & security → Authentication**. The checks run without requesting credentials or changing authorization rules.

- **Polkit service** checks that the system authority responds.
- **Graphical agent** checks for known agents. It can detect an agent in another login or miss a custom one.
- **Authentication helper** checks the helper socket or legacy executable.

Choose **Refresh** to repeat the checks. Only a real request can confirm that a prompt reaches this session. See [Hyprland dialogs](typography.md#hyprland-dialogs) for styling.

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
