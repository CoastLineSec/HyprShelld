# Arrange and lock your screen

[User guide](../index.md) · [Lock & Login](../lock-login.md)

## Keep your desktop coordinated

The lock screen follows these desktop preferences.

| Preference | Change it in |
| --- | --- |
| Light/dark appearance and schedules | [Appearance](../appearance-automation.md) |
| Palette, primary color and companion color | [Colors](../colors.md) |
| Default and per-display images | [Wallpaper](../wallpaper.md) |
| Font family and icon theme | [Appearance → Typography & icons](typography.md#shared-fonts-and-icons) |
| Hour format, region, AM/PM and seconds | [Time](../time.md) |
| Border thickness and corner radius | [Bar → Shared shell border](../bar.md) |

Saved choices apply when the next lock screen opens. An already-running lock
screen retains its appearance. Border thickness adds space outside the
authentication field. It does not consume the field's content area.

## Arrange the screen

1. Choose **Lock** or **Login draft** in the preview.
2. Select **Clock**, **User icon**, **Authentication field**, or **System controls**.
3. Choose one of the nine screen anchors and adjust the horizontal and vertical
   offsets. Positive values move right and down. You can also drag the element
   in the preview. Keyboard-accessible controls make the same changes.
4. Choose wallpaper dimming and the number of blur passes.
5. Select **Save layout**. Dragging and changing layout controls do not save
   automatically. **Discard** restores saved values. **Use default layout**
   changes the draft and also requires saving.

The editor rejects overlapping elements and placements outside the reference
960 × 540 logical screen. Extra space below the field is reserved for native
authentication messages and, in the login draft, session selection. Smaller
outputs use a compact layout. Very small outputs can omit the decorative user
icon and clock to retain room for authentication and controls. Increasing the
shared border can also require compacting an older layout. Review the editor's
placement warning after such a change. The lock and login draft previews use
the wallpaper for the display containing Settings, including valid wallpaper
drafts. Blur is approximate and requires graphics support. The published login
preview uses the separate public copy of your appearance.
The screen uses a neutral user icon from the selected system theme.
If that theme has no suitable user icon, a built-in neutral symbol is used.

If the saved layout changes elsewhere, your unsaved work remains visible and
saving pauses. Select **Load saved** to discard that draft deliberately.
Unsaved changes also remain when navigating to another Settings page.

## Lock your session

Select **Lock now** or use the terminal.

```sh
hyprshelld-lock
```

This is an immediate manual lock request. Save any appearance draft first if
you want it used. For a shortcut, select the **Lock** shell action in
[Shortcuts & Submaps](../keyboard-shortcuts.md). Installing the package or opening
Settings does not add a binding or change another shell's existing lock setup.

Hyprlock performs authentication with the system's `hyprlock` PAM configuration.
HyprShelld does not receive or store your password. The lock process is managed
by the fixed user service `hyprshelld-lock.service`. Stopping the HyprShelld bar
or shell does not stop that service. Repeated requests do not launch additional
copies of the same unit. A detected competing session lock is not replaced.

Appearance preparation has a short deadline. If current preferences cannot be
prepared, the locker uses a validated previous presentation or the packaged
opaque fallback. An unavailable wallpaper does not prevent the native lock
attempt. A missing Hyprlock executable or service is reported as an error.

**Check that the lock screen appears before leaving.** Settings can report that Hyprlock started without knowing whether the session is locked. Configure [automatic locking and sleep protection](automatic-locking.md) separately.

## Lock status for other applications

When Hyprland confirms a HyprShelld lock, the `hyprshelld-lock-hint.service`
user unit reports `LockedHint=yes` to systemd-logind for the compositor’s
login session. This covers manual, idle and before-sleep locks with either
the native or stock Hyprlock backend. A rejected request leaves the hint
unchanged. If the locker exits while the desktop stays locked, the observer
keeps waiting for Hyprland to confirm an unlock, including by a replacement
locker. The observer does not restart or replace a locker.

This hint is advisory. If logind is unavailable or cannot associate the
compositor with a login session, the observer logs a warning. Locking and
authentication proceed independently. The reported hint may then be stale.
The sleep check still uses Hyprland’s own confirmation.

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
center or replay an old banner. [Notification center and session history](notifications.md#read-active-notifications)
