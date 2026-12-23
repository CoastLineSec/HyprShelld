# Lock on idle or sleep

[User guide](../index.md) · [Lock & Login](../lock-login.md)

## Choose automatic locking

Automatic locking is **off by default**, including after an upgrade. Opening
Settings leaves this unchanged. Use **Automatic locking** to set a delay.

1. Turn on **Enable automatic locking**.
2. Set **Lock after inactivity (minutes)**, from 1 to 1,440 minutes. The default
   is 5 minutes.
3. Choose **Lock before sleep**. This choice defaults to on, but takes effect
   only while automatic locking is enabled.
4. Select **Save locking**. Changes are drafts until saved. **Discard** restores
   saved values. **Use locking defaults** changes the draft and also requires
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
[Keep Awake widget](power.md#keep-the-desktop-awake) can pause idle locking.
Use **Lock** before leaving the desktop. Locking ends Keep Awake.

The card shows runtime status separately from saved preferences. If another
idle/screensaver manager is running, HyprShelld reports the conflict and does
not replace, reconfigure, or terminate it. Resolve that exact conflict using
the other manager's normal controls, then select **Retry automatic locking**.
Retry uses saved preferences. Save or discard any draft first. Dependency or
service failures are also shown here. If Settings cannot read the configuration,
an already-running idle service is left unchanged. Unavailable status is not
proof that automatic locking has stopped.

## Use the lock-screen controls

The HyprShelld native build adds **Sleep**, **Restart**, **Off**, **Mute**, and
volume down/up controls. Their position follows the saved **System controls**
group. Use the pointer, or **Tab / Shift+Tab** to move focus and **Enter / Space**
to activate a focused control. **Escape** returns to the authentication field
or cancels an open confirmation. Password entry remains with the native locker.

Sleep, restart and power-off require a separate confirmation with **Cancel**
selected first. **Tab** or the arrow keys choose between Cancel and Confirm.
Escape cancels. Availability depends on system policy and current logind
inhibitors, and is checked again when you confirm. Actions requiring an
administrator authentication prompt are unavailable here. HyprShelld does not
add passwordless power permissions.

Lock-screen audio controls use the existing session’s default output through
HyprShelld's Audio service. When that output is unavailable, the helper can use
WirePlumber’s `wpctl`. Volume changes in five-percent steps, with increases capped at 100
percent. Without a suitable audio session, the controls are unavailable. There
is no pre-login audio server or device/mixer configuration on this screen.

The [Arch package](../installation.md#build-a-local-package) includes the matching
native lock build. A manual source installation can include it using the
[native build instructions](../../tools/BUILDING.md#optional-native-lock-controls).
If the private build is missing or incompatible, HyprShelld falls back to stock
Hyprlock. **Stock fallback locking has no added system controls**. The Settings
preview is not a promise that those controls are available in that installation.
