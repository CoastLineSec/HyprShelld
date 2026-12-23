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

## Check screen, microphone and camera use

[Add **Privacy Indicator** to your bar](../bar.md#build-your-bar). A gray icon turns amber and gains a dot when its resource is in use. Click it to see which apps are receiving that stream. Stop sharing in the app that started it.

- A browser can appear under both microphone and camera during a call. The indicator shows the browser's name and leaves out tab titles. An OBS Studio preview can appear under screen capture before you start recording.
- When PipeWire reports a Flatpak app ID, the panel uses it to look up the installed name and icon. The ID helps distinguish apps with the same name. If the desktop has no matching entry, the panel shows the ID alone.
- Details open on the display you clicked. Each widget keeps its own appearance and USB camera settings.

Under **Desktop & panels → Widgets**, choose **Configure…**. Turn off **Show idle icons** to show only active icons and warnings. Choose **Idle color** and **Capture color** independently, then **Save**. Both colors apply to all three icons on that widget. Theme colors follow your palette. High contrast takes precedence.

**App unavailable** means the desktop reported activity without identifying the app. A name can appear a moment later. **Status unavailable** means monitoring is incomplete. Check PipeWire and, for screen sharing, the portal above.

The widget follows active PipeWire connections, including virtual audio inputs. Unidentified video sources and direct screen shares started before the bar can go undetected.

### Check USB cameras

Some apps use a webcam directly. To check for this, enable **Check USB cameras** in the widget settings and choose **Save**. This option is off by default on every bar.

- **USB camera activity** means a supported camera has an active video input. USB status alone cannot identify the app or tell you whether it is recording. When PipeWire reports the same camera, the panel shows its receiving apps instead of a second USB entry.
- The check uses Linux device status while your local desktop is active and unlocked. It stops on lock. It needs no administrator access.
- Short activity and cameras using other transfer methods can go undetected. An idle icon cannot confirm that a camera is off.

The widget keeps no history and never reads audio, video or shared images.
[What to check if the camera light stays on](../setup/diagnostics.md#the-camera-light-is-on-but-the-indicator-is-idle).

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
