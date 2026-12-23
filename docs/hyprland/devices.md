# Set up one device

[User guide](../index.md) · [Input](../input.md)

## Check the name

Open **Input → Devices** and choose **Refresh**. Match the exact session
name. Identical devices can receive different numbers depending on connection
order. A keyboard's active keymap describes the current session, even when
you've saved a different layout for next time.

| Status | What to check |
| --- | --- |
| Not observed when last checked | Reconnect the device and refresh |
| Connection unknown | Hyprland may only supply a count for this device type |
| Saved kind differs | Compare the profile's category with the connected device |
| Connection status unavailable | Check that the Hyprland session is available before changing any names |

## Create a profile

1. Select **Manage device profiles** or open **Input & devices → Device profiles**.
   For keyboards use **Choose keyboard…**. Otherwise choose **Add device**.
2. Replace `new-device-N` with the exact **Hyprland device selector** and
   select its category. Spaces and hyphens can count as the same name.
3. Check **Override** only for fields you want to set independently.
   Checking a field supplies an initial value. Review it before saving.
   For example, virtual keyboard sharing initially selects **Never**, while
   the global default is **Except input methods**.
4. Choose **Done** or **Back to devices**. Review the list and choose
   **Save device settings**. Check that the configuration is staged for
   your next sign-in.

Hyprland 0.57.2 adds per-device custom scroll curves, mapped displays and
device tags. Give two keyboards the same tag, such as `desk`, to target both
with one [shortcut filter](submaps.md). A device can carry several
comma-separated tags.

## Return to defaults safely

**Keep your only keyboard and pointer enabled.** Switching off **Device
record enabled** can send `enabled = false` to the device and stop its input.

To inherit one setting, clear its **Override**. To inherit everything on
one device, choose **Remove from draft** or **Remove**. Save and sign in
again. **Reset to defaults** clears *all* profiles from the draft. Choose
**Discard draft** to restore the saved list.

Up to 256 profiles are supported. After any change, test the actual device.
Hardware can ignore unsupported options even when saving succeeds.
