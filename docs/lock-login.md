# Lock & Login

[User guide](index.md) · [Settings basics](settings.md)

Use **Settings → Lock & Login** to arrange the clock, user icon, authentication
field and system controls as one coordinated screen, choose when your
session locks automatically, and manage the optional login companion.
HyprShelld uses native Hyprlock authentication;
the Settings preview is not an authentication surface.

## Keep your desktop coordinated

There are no separate lock-screen copies of these preferences:

| Preference | Change it in |
| --- | --- |
| Light/dark appearance and schedules | [Appearance](appearance-automation.md) |
| Palette, primary color and companion color | [Colors](colors.md) |
| Default and per-display images | [Wallpaper](wallpaper.md) |
| Font family and icon theme | [Appearance → Typography & icons](appearance.md#shared-fonts-and-icons) |
| Hour format, region, AM/PM and seconds | [Time](time.md) |
| Border thickness and corner radius | [Bar → Shared shell border](bar.md) |

Saved choices apply when the next lock screen opens. An already-running lock
screen retains its appearance. Border thickness adds space outside the
authentication field; it does not consume the field's content area.

## Arrange the screen

1. Choose **Lock** or **Login draft** in the preview.
2. Select **Clock**, **User icon**, **Authentication field**, or **System controls**.
3. Choose one of the nine screen anchors and adjust the horizontal and vertical
   offsets. Positive values move right and down. You can also drag the element
   in the preview; keyboard-accessible controls make the same changes.
4. Choose wallpaper dimming and the number of blur passes.
5. Select **Save layout**. Dragging and changing layout controls do not save
   automatically. **Discard** restores saved values. **Use default layout**
   changes the draft and also requires saving.

The editor rejects overlapping elements and placements outside the reference
960 × 540 logical screen. Extra space below the field is reserved for native
authentication messages and, in the login draft, session selection. Smaller
outputs use a compact layout; very small outputs can omit the decorative user
icon and clock to retain room for authentication and controls. Increasing the
shared border can also require compacting an older layout; review the editor's
placement warning after such a change. The preview shows the default wallpaper assignment
and an approximation of native blur; per-output images are selected at lock time.
The user icon is a neutral icon from the selected system theme, not an account photo.
If that theme has no suitable user icon, a built-in neutral symbol is used.

If the saved layout changes elsewhere, your unsaved work remains visible and
saving pauses. Select **Load saved** to discard that draft deliberately.
Unsaved changes also remain when navigating to another Settings page.

## Lock your session

Select **Lock now**, or run:

```sh
hyprshelld-lock
```

This is an immediate manual lock request. Save any appearance draft first if
you want it used. For a shortcut, select the **Lock** shell action in
[Shortcuts & Submaps](keyboard-shortcuts.md). Installing the package or opening
Settings does not add a binding or change another shell's existing lock setup.

Hyprlock performs authentication with the system's `hyprlock` PAM configuration.
HyprShelld does not receive or store your password. The lock process is managed
by the fixed user service `hyprshelld-lock.service`. Stopping the HyprShelld bar
or shell does not stop that service. Repeated requests do not launch additional
copies of the same unit; a detected competing session lock is not replaced.

Appearance preparation has a short deadline. If current preferences cannot be
prepared, the locker uses a validated previous presentation or the packaged
opaque fallback. An unavailable wallpaper does not prevent the native lock
attempt. A missing Hyprlock executable or service is reported as an error.

**A running process is not proof of a locked session.** Stock Hyprlock does not
give Settings an external protocol-ready receipt, so Settings reports process
status rather than declaring the screen securely locked. Verify the actual
lock screen before leaving the computer. Manual locking does not enable the
automatic-locking preferences below, and process status is not a guarantee of
lock acquisition or suspend protection.

## Notification privacy with Hyprlock

Open **Settings → Privacy & security → Lock & Login** or select **Privacy**
in the notification center. The **Lock screen privacy…** button in
Notifications settings opens the same switch.

**Hide notifications on the lock screen** starts on for new and existing
profiles. Leave it on to hide sender names, message text and the active
count on every locked display.

Turn it off before locking to show a read-only preview on the managed Hyprlock
screen. Anyone looking at the display can read the sending app, title and body
of the latest active notification and see how many notifications are active.
Closing or expiring a notification updates the preview. Turning hiding back
on clears an open lock-screen preview at its next refresh. The packaged fallback
screen stays private. A prepared output needs enough space clear of the clock,
authentication field and controls to show a preview.

Locking closes the desktop notification center and withdraws its banners in
either mode. The lock-screen preview requires the HyprShelld notification
provider and confirmation of your preference from the configuration service.

Notifications can still arrive, be updated, and expire while locked. If you
enabled **Session history**, the usual expiry and retention rules continue to
apply. After unlocking, click the bell to read what is still active or open
**History** to read eligible expired items. Unlocking does not reopen the
center or replay an old banner. [Notification center and session history](bar.md#read-active-notifications)

## Choose automatic locking

Automatic locking is **off by default**, including after an upgrade. Opening
Settings does not turn it on. In the **Automatic locking** card:

1. Turn on **Enable automatic locking**.
2. Set **Lock after inactivity (minutes)**, from 1 to 1,440 minutes. The default
   is 5 minutes.
3. Choose **Lock before sleep**. This choice defaults to on, but takes effect
   only while automatic locking is enabled.
4. Select **Save locking**. Changes are drafts until saved. **Discard** restores
   saved values; **Use locking defaults** changes the draft and also requires
   saving. Layout and automatic-locking drafts have their own Save buttons on
   this same page.

Saved automatic locking runs through Hypridle while the HyprShelld shell is
running. Saving preferences does not start the shell. Turning off automatic
locking disables both inactivity locking and lock-before-sleep coordination,
but retains the timeout and sleep choice for next time. Stopping the shell
stops its idle companion. Neither action unlocks an existing lock screen, and
manual locking remains available independently.

When you select **Suspend** or **Hibernate** in the Power menu with both
locking options enabled, HyprShelld waits for Hyprland to confirm the session
is locked. If the lock fails or takes too long, the shell cancels the sleep
request. If the system refuses sleep after locking, the screen stays locked.
With either option turned off, the Power menu lets the system handle sleep
without requesting a lock of its own.

Some systems require authentication to sleep. When locking is enabled, the
Power menu asks while your desktop is still visible. If other users are signed
in, system policy can require additional authorization. If the shell cannot
determine which permission is needed, or the system cannot retain the grant
through locking, the menu explains why the session stays open.

Other sleep requests, such as closing a laptop lid, still use Hypridle’s
limited delay to acquire the lock. The system can go to sleep when that delay
expires. Applications can also inhibit inactivity locking. The optional
[Keep Awake widget](bar.md#keep-the-desktop-awake) can pause idle locking.
Use **Lock** before leaving the desktop. Locking ends Keep Awake.

The card shows runtime status separately from saved preferences. If another
idle/screensaver manager is running, HyprShelld reports the conflict and does
not replace, reconfigure, or terminate it. Resolve that exact conflict using
the other manager's normal controls, then select **Retry automatic locking**.
Retry uses saved preferences; save or discard any draft first. Dependency or
service failures are also shown here. If Settings cannot read the configuration,
an already-running idle service is left unchanged; unavailable status is not
proof that automatic locking has stopped.

## Use the lock-screen controls

The HyprShelld native build adds **Sleep**, **Restart**, **Off**, **Mute**, and
volume down/up controls. Their position follows the saved **System controls**
group. Use the pointer, or **Tab / Shift+Tab** to move focus and **Enter / Space**
to activate a focused control. **Escape** returns to the authentication field
or cancels an open confirmation. Password entry remains with the native locker.

Sleep, restart and power-off require a separate confirmation with **Cancel**
selected first. **Tab** or the arrow keys choose between Cancel and Confirm;
Escape cancels. Availability depends on system policy and current logind
inhibitors, and is checked again when you confirm. Actions requiring an
administrator authentication prompt are unavailable here; HyprShelld does not
add passwordless power permissions.

Lock-screen audio controls use the existing session’s default output through
HyprShelld's Audio service. When that output is unavailable, the helper can use
WirePlumber’s `wpctl`. Volume changes in five-percent steps, with increases capped at 100
percent. Without a suitable audio session, the controls are unavailable. There
is no pre-login audio server or device/mixer configuration on this screen.

The [Arch package](installation.md#build-a-local-package) includes the matching
native lock build. A manual source installation can include it using the
[native build instructions](../tools/BUILDING.md#optional-native-lock-controls).
If the private build is missing or incompatible, HyprShelld falls back to stock
Hyprlock. **Stock fallback locking has no added system controls**; the Settings
preview is not a promise that those controls are available in that installation.

## Add the optional login screen

The separate `hyprshelld-login` package supplies a native Hyprlogin-based
frontend, greetd integration and the packaged HyprShelld desktop session. It is
optional: manual and automatic locking do not require it. Installing or upgrading
the package does not select a new display manager or interrupt your session.
See [Installation](installation.md) for package instructions.

The page separates three choices:

| Choice | What it changes |
| --- | --- |
| **Login draft** | A personal preview of the layout you are editing. |
| **Login appearance** | A public copy of saved settings for the computer's login screen. |
| **Login at startup** | Which display manager is selected for a later boot. |

The preview's username, session labels and controls illustrate the native
layout. They are not interactive authentication controls. **Published login**
is read-only and shows the inspected public copy, with its own colors, clock
format, typography and default wallpaper. Unsaved personal changes do not alter
that preview. This preview uses a neutral user symbol so inspecting another
published icon theme cannot change Settings' own theme. Native login resolves
the published system icon theme. Native font rendering and blur can differ
slightly from QML.

### Share a saved appearance

1. Save your preferred layout and shared appearance settings.
2. In **Login appearance**, select **Share automatically** or **Share manually**.
3. Read the privacy notice, then authorize the change as an administrator.
4. With manual sharing, select **Publish saved appearance**. Automatic sharing
   publishes later saved changes while the shell configuration service runs.
   You can close Settings after saving.
5. Check publication status and select **Published login** to inspect the copy.

Only one account supplies the public appearance. Enrolling another account
replaces the previous account's permission to publish; the existing public
appearance stays in place until a new one is published successfully. Changing
automatic/manual mode also requires administrator approval. Publishing from
the enrolled account does not request administrator approval again.

**Public means readable before sign-in and by other local accounts.** Publication
copies sanitized wallpaper images and shares palette, font/icon names, time
format and layout data. It does not publish home-directory paths, original image
metadata, private font files, account photos, location coordinates, passwords or
arbitrary configuration commands. Choose only images you want to make public.
System-installed fonts and icon themes are used when available; otherwise the
greeter uses safe fallbacks. Private or encrypted home directories need not be
available for the published appearance to load.

Default and per-output images, including paired light/dark images, are copied.
An already-accepted desktop rotation image can be published; publication does
not start a rotation or run a slideshow before sign-in. A fixed light/dark time
schedule selects the appearance when the login screen opens, using the system
clock. An already-open login screen keeps its prepared appearance; the clock
itself continues updating. The published preview represents the next login
presentation, not a live view of another screen. Solar scheduling and following
the desktop retain the last published effective mode; login does not calculate
your location or start the desktop color service.

Missing images, unavailable color data or a failed publication retain the last
valid public copy. Status explains when publication is waiting or failed;
**Publish saved appearance** lets you retry after resolving the cause. A request
being accepted is not the same as a completed publication.

Preparing that appearance when login opens has a short, bounded allowance for
display discovery and image loading. If preparation fails or takes too long,
login uses an opaque fallback so authentication remains available. This is
separate from lock-screen timing and does not impose a password-entry timeout.

**Stop sharing** revokes future publication permission. It deliberately retains
the last published appearance and does not change the display-manager selection.
It is not an image-deletion or privacy-erasure action. Re-enroll and publish a
nonpersonal appearance before stopping sharing if you no longer want your
previous images displayed publicly.

### Select login for the next boot

In **Login at startup**, select **Use at next boot…**, review the confirmation,
then authorize it as an administrator. HyprShelld preserves the exact previous
display-manager selection, including an absent selection. Its greetd
configuration is separate from `/etc/greetd/config.toml`, which is not overwritten.

This changes the next-boot selection only. It does not stop or restart the
running login manager, log you out, reboot, or establish that HyprShelld login
is currently running. Appearance sharing alone never selects a display manager.
Keep a working administrator recovery console available before deliberately
testing a new login setup.

**Restore previous login…** restores the saved selection without interrupting
the current session. If the previous selection was absent, restoration leaves
no display manager selected. Restoration refuses to overwrite an unrelated
administrator change; a conflict is shown instead. An unavailable service means
Settings cannot inspect the selection, not that the selection was disabled.

### Sign in and return safely

The packaged login uses greetd and the system's existing authentication policy.
Passwords remain within the native greeter and authentication conversation;
the shell and Settings do not handle them. Select the packaged **HyprShelld**
session for the supported graphical handoff. Startup diagnostics go to the
journal rather than the ordinary login-to-desktop display. A failed desktop
launch returns to graphical login. Its startup-status message can explain a
known failure or an unconfirmed start; if that separate status check is
unavailable or times out, login remains usable without the message. An absent
message is not proof that the desktop started successfully.

The desktop session preserves your normal Hyprland Lua entrypoint and its
relative includes. If it is absent, the package provides a minimal default.
Existing custom startup commands are not removed: commands that start another
shell can still do so. Arbitrary custom programs that write directly to a VT,
other desktop sessions, firmware output and administrator recovery consoles
are outside the supported text-free handoff. A shell already started by custom
configuration may have no first-frame advisory; that is not reported as a
confirmed desktop frame.

### Remove the companion

Restore the previous login selection first. Do not remove the companion while
its login service is active; boot into the restored login setup or use an
administrator recovery session after deliberately stopping the old session.
The Arch package has a pre-transaction guard that refuses removal when the
login service is active, its state is unknown, or restoration cannot be safely
completed. It never stops the running login manager for you. Do not bypass that
guard: removal must not leave the machine pointing at a deleted greeter.

## Native limits and troubleshooting

Configure display resolution and scale before opening lock or login. Each native
screen keeps its prepared layout for that instance; changing scale while it is
already displayed does not regenerate the saved arrangement.

Stock Hyprlock may expand its input field for unusually long PAM prompts.
Unusual authentication modules, multi-factor prompts, screen readers, on-screen
keyboards and uncommon display sizes require native testing; the Settings
preview cannot qualify them. A newly attached output uses an opaque emergency
authentication layout rather than an individually prepared wallpaper and
arrangement. Do not change PAM to work around a visual issue without
understanding the authentication implications.

If locking reports an unavailable service, verify the installed package and
graphical user-session environment. If another locker owns the session, use that
locker normally rather than terminating it. For general diagnostics, see
[Troubleshooting](troubleshooting.md) and [Manage HyprShelld](managing.md).
