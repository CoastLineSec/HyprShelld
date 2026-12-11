# Time

[User guide](index.md) · [Bar](bar.md)

Open **Settings → Time** to synchronize or correct the clock, choose the
computer's time zone and set how HyprShelld displays time. You can also
[set the system date and time format](#set-the-system-date-and-time-format)
for all users. The shared HyprShelld format applies to
the bar, appearance and Night Light
schedules, wallpaper rotation, and human-readable status timestamps. The same
format and seconds choice are used by the bar, your next lock screen, and the
login appearance draft. If you enable
[login appearance sharing](lock-login.md#share-a-saved-appearance), the public
login copy receives those saved choices too; manually shared copies change
only when you publish again.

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
the zone [offline](../data/timezones/README.md) and saves only the on/off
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

## Choose your time format

1. Open **Time** in the Settings sidebar. You can also choose **Time settings** from the bar clock’s calendar.
2. Choose **12-hour** or **24-hour** under **Hour format**.
3. In 12-hour time, choose **Leading zero** and **Show AM / PM**. These choices
   apply throughout HyprShelld, including the bar. In 24-hour time, hours always
   use two digits, such as `09:41`; neither of these extra controls is needed.
4. Turn on **Show seconds** to include seconds in the shared clock display.
5. Leave **Regional time formatting** on **Follow system**, or choose a region
   for localized digits, separators and AM/PM labels.
6. Check the single live preview, which includes your seconds choice. Each
   selection saves automatically.

**Reset time preferences** returns to the current system region's hour format and
follows the system region, with no leading hour zero and AM/PM shown in
12-hour time, and turns seconds off.
Switching to 24-hour time remembers your 12-hour choices for when you switch back.
Upgrading an older HyprShelld configuration preserves its previous 12-hour
display; a new configuration starts with the system region's hour format.

These preferences are personal. Changing or resetting them leaves the system
defaults alone.
Schedules still run at the same saved local times when you change the display
format. Machine-readable timestamps and durations keep their existing formats.

## Share the hour format with compatible apps

In **Settings → Time → Display & region**, turn on **Share time format with
compatible apps**. Sharing starts off. Turning it on sends your saved 12-hour
or 24-hour choice to the GNOME clock format setting for your account. Apps
that follow this setting can use that choice. Apps with their own settings
may display a different format.

While sharing is on, changing the hour format updates the app setting.
**Reset time preferences** does this only if it changes the hour format.
The reset leaves the sharing switch alone. Seconds, leading zeros, AM/PM
labels and regional preferences stay private to HyprShelld.

If another app changes the setting, HyprShelld leaves that change in place
when you reopen Settings or restart the shell. Choose **Share again** to
replace it with your saved format. **Refresh** checks the setting without
writing to it.

If sharing fails or the setting is missing or locked, you can still save
your HyprShelld format. Turning off sharing stops future updates and leaves
the apps’ current choice in place.

## Set the system date and time format

Use **System date and time format** below **Display & region** to set the
default for everyone on the computer. Applications that follow the system
use the region's date and time conventions. This action leaves your personal
hour format, seconds and leading zero choices unchanged.

1. Check the current default. **Follows system language** means the computer
   uses its language setting for dates and times.
2. Choose an installed region and review the example. Settings suggests
   your personal region when it's installed. Selecting a region here only
   previews it. Choose **Refresh** to check for newly installed formats.
3. Select **Use as system default** and authenticate if prompted. The button
   is disabled when the selection already matches the current format.

The change affects the system's `LC_TIME` setting. It leaves the clock,
time zone, language, keyboard and other regional settings alone. Some apps
use the new default after you sign out and back in. Others use their own
preferences. To switch back, select the previous format and apply it again.

If you can't find a region, check that its UTF-8 locale is installed.
HyprShelld lists supported installed formats and does not install missing
ones. If Settings can't confirm a change, use **Refresh** to check the
default before trying again.

## Customize the Date & Time widget

1. Open **Settings → Bar → Widget order** and choose **Configure** beside **Date & Time**.
2. Select **Date & time**, **Time only** or **Date only**. For the combined
   face, choose **Side by side** or **Stacked** and use **Order** to put the
   time or date first. On left and right bars both parts stay upright, with
   the first part at the top. The compact date follows your regional month
   and day order.
3. For a stacked face, choose **Equal size**, **Larger time** or **Larger
   date** under **Text emphasis**. For a small date above a larger clock,
   place the date first and choose **Larger time**. Swapping the order keeps
   the emphasis on the same part. **Stack alignment** lines up both parts
   with the left edge, center or right edge inside the widget. Center is the
   default. The preview uses the same alignment on a side bar.
4. For a face with a date, choose **Short**, **Long** or **Custom**. A custom
   Qt date pattern such as `yyyy-MM-dd` shows a year, month and day. The date
   format applies on horizontal bars. Side bars always use the compact date.
5. Under **Click opens**, choose **Calendar** or **Time settings**. Each face
   supports either action. Check the preview and save.

A new installation starts with a centered, combined clock that opens the
calendar. A horizontal bar shows the time followed by the date on one line.
Upgrading preserves each clock's saved face, date format, position, visibility
and click action. Hover over the clock for the full date and time.

## Place the time and date separately

1. In **Settings → Bar → Widget order**, choose **Separate widgets** beside
   **Date & Time**. **Time** and **Date** appear next to each other in the
   same region, in your chosen order.
2. Move either entry to **Start**, **Center** or **End**. Use **Earlier** or
   **Later** to position it among the other widgets. For example, put Date
   beside your workspaces and keep Time in the center.
3. Use **Configure** on either entry to choose what it opens. Both start
   with the original clock's click action. **Hide** removes just that entry
   from the bar. **Show** brings it back in its saved position.

To rejoin them, choose **Combine here** beside the entry whose position
you want to keep. If several dates or times are eligible, choose the one
to combine by its region and position. The combined clock uses the date
entry's date format and the chosen location's click action, visibility,
layout, order and text emphasis. If you combine at a hidden entry, use
**Show** beside the combined clock to display it.

Widget order edits the main bar layout. Changes appear on the displays
using that layout. The shared hour format and seconds setting continue to
apply to every clock.

## Browse the month from the bar

Click a clock set to **Calendar** to open the current month on that display.
Today has an outline, the selected date has a filled background, and a dot
under a date marks an event from a selected calendar. Use the arrow keys to move between dates.
Use the month arrows or Page Up and Page Down to browse across months and years.
Choose **Today** or press **T** to return to the current date.

Click a day or press Enter on it to read its agenda in the popout. All-day
events appear first, followed by timed events in your desktop time format.
Choose **Back** to return to the month you were browsing with the same day
selected. Press Escape or click the clock again to close the popout.

To manage the selected day, use the action at the bottom of its agenda.

- **More details** opens the selected day in Calendard. If an event draft is
  open, Calendard brings it forward. Finish or cancel the edit to see the
  requested day.
- **Open in default calendar** launches your chosen calendar application.
  It opens in its usual view.
- **Choose calendar app** appears when the preferred application is unavailable.
  Selecting a listed application sets the desktop default for calendar files
  and returns you to the agenda. Choose **Open in default calendar** to launch it.

On a fresh HyprShelld desktop, the agenda uses Calendard when it is enabled.
An existing desktop calendar preference takes precedence.

When Calendard is the enabled default and local events are visible, choose
**Add event** to enter a title for the selected day. Leave **All day** checked
or enter a local start and end time. **Save event** adds it to the HyprShelld
local calendar and returns you to that day. On first use, saving the first
event creates the local calendar. Use **More details** for events that span
several days or need other calendar options.

If you change your default app or the calendar becomes read-only while you
are typing, the draft stays in the open form. You can save when Calendard is
the default again and the local calendar is writable.

Select an editable event in the agenda to see its details. Choose **Delete
event** and confirm to remove it. For a repeating event, choose **Only this
occurrence** or **Entire series** before confirming. You can go back from the
confirmation and keep the event. When another calendar is the default, use
**Open in default calendar** to manage its events.

### Choose calendars for a clock

In **Widget order**, choose **Configure** beside the clock and set **Click opens**
to **Calendar**. Each clock starts with local events visible and no shared
calendars selected. You can turn off **Show local calendar events** independently.
The agenda works with Calendard closed or disabled and with another default app.

To include a CalDAV calendar, first [enable calendar sharing in Online
Accounts](online-accounts.md#share-calendars-with-applications). Then select it
under **Shared calendars** for the clocks where you want to see it. Splitting
a clock copies its selection to both widgets. Combining them keeps the
selection of the widget you combine them into.

Shared entries show the calendar name and color. They are read-only in the
widget. **Add event** always saves to the local calendar. **Cached** marks
previously downloaded events that may be out of date. Pausing sharing hides
that account’s events from the clock. If a selected calendar is unavailable,
you can leave it selected for when it returns or remove it in **Configure**.
Changing a clock’s selection leaves account sharing and downloaded data intact.

With **No calendars selected**, you can still browse the month. **No local
calendar yet** means the local calendar has not been created. **Calendar
unavailable** means the read failed. If only some calendars respond, the
agenda shows available events with a warning. Reopen a day to refresh it.

**Time settings** opens the shared clock preferences. The first weekday follows
Calendard’s **First day of the week** preference, which defaults to your region. [Calendard guide](calendard.md)

To turn off every Date & Time entry together, use **Settings → Components →
Bar Widgets → Date & Time**. Their preferences, positions and individual
visibility choices stay saved. Shared time formatting continues to apply to
lock and login clocks.

## Select a scheduled time

Schedule editors use separate hour and minute choices, plus AM/PM in 12-hour
mode, even if you hide AM/PM in time displays. This keeps morning and evening
unambiguous when editing a schedule. Choose each part; you do not need to type
a format string. Midnight is
**12 AM** and noon is **12 PM**. The order and spelling of the day period follow
your selected region.

[Appearance schedules](appearance-automation.md#fixed-time-schedules) save both
times with **Apply times**. Night Light saves each valid selection immediately.
[Wallpaper rotation](wallpaper.md) remains a draft until you save the wallpaper
settings.

Fixed schedules keep their local times when you travel. For example, a daily
wallpaper change set for 09:00 moves to 09:00 in the new zone. After sleep
or a clock correction, appearance and Night Light use the current time.
Wallpaper rotation combines missed changes into one update. Switching
between 12-hour and 24-hour display leaves these schedules unchanged.

## Unavailable controls

If shared Time preferences are unavailable, reconnect or update the settings
service. A failed save reports an error; the previously saved preference stays
in effect. These controls use the settings service, not the component service;
they do not depend on an enabled bar widget.

For service and configuration help, see [Troubleshooting](troubleshooting.md).
