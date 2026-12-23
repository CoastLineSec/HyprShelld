# Synchronize the clock and choose a time zone

[User guide](../index.md) · [Time](../time.md)

Open **Settings → System → Time**.

## Keep the clock synchronized

Turn on **Set time automatically** to use the computer's network time
service. Authenticate if prompted. This affects everyone on the computer.
You can keep a manually selected time zone while using network time.

| Status | Meaning |
| --- | --- |
| Off | The system's network time service is off. |
| Waiting for synchronization | The service is on. The system hasn't confirmed synchronization yet. Check your network connection if this persists. |
| Synchronized | The service is on and the system reports a synchronized clock. |
| Unavailable | The system time service is unreachable or has no available provider. |
| Couldn’t read status | The system returned incomplete or invalid clock information. |

Settings checks periodically while the page is open. Choose **Refresh status**
to check immediately. This reads the current state without restarting the
service or forcing a sync. If a change was interrupted, check the status
before trying again. HyprShelld never repeats the request automatically.

The switch uses the existing system provider. If several providers are
registered or HyprShelld can't verify which one the system would use,
the status stays visible and switching is disabled. An administrator can
review the computer's network time configuration. HyprShelld leaves server
addresses and provider configuration files alone.

## Set the date and time manually

If the clock is off by a whole hour, check the [time zone](#choose-a-time-zone)
first. Changing the clock affects everyone on this computer and can affect
scheduled tasks and certificate checks.

1. Turn off **Set time automatically** if it's on. Wait for the system to
   confirm that network time is off, then select **Set time manually…**.
2. Check the displayed time zone. Choose the local date, hour, minute and
   second. In 12-hour mode, choose **AM** or **PM** even if the bar hides it.
   The selected time stays still while you edit.
3. Select **Apply** and authenticate if prompted. **Cancel** discards the edit.
   Neither action changes the time zone or turns network time back on.

When the clocks move forward, some local times don't exist. Choose another
time if Settings flags a skipped time. When the clocks move back, select the
first or second occurrence using the UTC offsets shown.

An edit expires after five minutes. If the date, time zone or synchronization
state changes while you're editing, reopen the editor and check the current
time. The system may reject dates outside its supported range. If Settings
can't confirm a change, check the clock before trying again. It won't retry
automatically.

## Choose a time zone

The map shows a representative city for the current zone when one is available.
The card shows its local time, date, UTC offset and daylight-saving status.
The installed time-zone rules take care of seasonal changes.

1. Select a place on the map or search for a city, country, zone name,
   identifier such as `America/Detroit`, or offset such as `UTC+05:45`.
   Use the arrow keys and Enter to preview a search result.
2. Check the **Time zone preview**. A point near a border or at sea may
   suggest the nearest city. Check the identifier before accepting it.
   Browsing and **Cancel** leave the computer's time zone alone.
3. Choose **Apply time zone** to change local time for everyone on this
   computer. Authenticate if prompted. Applying a manual choice turns off
   automatic selection first. If authorization is canceled or denied,
   automatic selection stays off.

Manual selection works offline without location permission. A zone change
leaves clock synchronization, the underlying UTC time and regional formatting
alone. **Reset time preferences** only resets display choices.

## Use your location

**Set time zone automatically** starts off. Turn it on and allow GeoClue
to use your location. GeoClue may use network services. HyprShelld looks up
the zone [offline](../../data/timezones/README.md) and saves only the on/off
choice for this feature. The pin marks the approximate location, rounded to
a tenth of a degree. It stays in place while you preview another zone.

HyprShelld checks the location even when Settings is closed. It keeps the
existing zone if the reading is 15 minutes old, has an accuracy radius over
20 km, or could cover more than one zone. If location permission was denied,
allow access and choose **Try again**.

Automatic changes use the system's existing permissions. When authorization
is needed, review the proposed zone and choose **Approve detected zone**.
HyprShelld never opens an authentication prompt in the background. Turn off
automatic selection to stop using location for time zones. Appearance and
Night Light keep their own location choices.
