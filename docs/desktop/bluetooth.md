# Pair a Bluetooth device

[User guide](../index.md) · [Settings](../settings.md)

Open **Settings → Input & devices → Bluetooth** or click Bluetooth on the bar. You can connect devices from either place.

## Choose a Bluetooth adapter

Select **Adapter**, then switch **Adapter power** on. Turning it off disconnects devices on that radio. **Automatic** picks the first available adapter in address order. If you select a specific adapter, the shell remembers it and returns to it when you reconnect it.

## Pair a new device

1. Put the accessory in pairing mode. Select **Pair a new device**. The scan stops after 30 seconds. **Stop scan** keeps the results.
2. Check the address if names match. Choose **Pair** and keep this panel open. Closing it or switching adapters cancels a pending request.
3. Compare all six digits if both devices show a code. **Decline** a mismatch. For a keyboard, type the displayed code on that keyboard and press **Enter**. If a field appears, enter the device PIN or passkey.
4. Find the accessory under **Paired devices** and choose **Connect** if necessary. **Disconnect** keeps the pairing.

## Manage a paired device

Select **⋯** beside a paired device. Battery percentages appear when BlueZ reports them.

| Action | Effect |
| --- | --- |
| Trust device | Allows Bluetooth services without repeated approval. Only trust devices you recognize. **Revoke trust** keeps the pairing. |
| Rename | Changes the local BlueZ alias, visible in other apps that use it. |
| Block device | Disconnects the accessory and prevents reconnection on this adapter. Have another way to type or move the pointer before blocking a keyboard or mouse. |
| Unblock device | Permits connections again. Choose **Connect** if needed. |
| Forget device | Removes the pairing after confirmation. Pair again to reconnect. |

## Make this computer discoverable

Choose **Make discoverable** to let nearby devices find the selected adapter. Scanning for accessories leaves this setting unchanged. Choose **Stop** to hide it early. The timer continues when you close the panel.

The shell keeps timeouts up to three minutes. Starting visibility with an unlimited or longer timeout sets it to three minutes for future sessions too. If the start time is unknown, the panel can show **Discoverable** without a countdown.

To change the advertised name, select **Change name… → Save name** in Settings. This changes only the selected radio’s public Bluetooth name.

## Show connected devices or battery percentages

Under **Desktop & panels → Widgets**, choose **Configure…** beside Bluetooth. Pick an icon, a count or up to three battery levels, lowest first. Choose the order, emphasis and stack alignment, then **Save**. Hover to match levels to devices.
