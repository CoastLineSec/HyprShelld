# Time

[User guide](index.md) · [Bar](bar.md)

Use **Settings → Time** for all clock display controls, including **Show
seconds**. The shared format applies to the bar, appearance and Night Light
schedules, wallpaper rotation, and human-readable status timestamps. The same
format and seconds choice are used by the bar, your next lock screen, and the
login appearance draft. If you enable
[login appearance sharing](lock-login.md#share-a-saved-appearance), the public
login copy receives those saved choices too; manually shared copies change
only when you publish again.

## Choose your time format

1. Open **Time** in the Settings sidebar, or click the bar's Time widget.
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

These are HyprShelld display preferences. They do not change the machine's
clock, time zone, synchronization, system language, or other applications.
Schedules still run at the same saved local times when you change the display
format. Machine-readable timestamps and durations keep their existing formats.

## Customize the Time widget

The default widget appears in the center of each bar. To hide it, use
**Components → Bar Widgets → Time**. Disabling it preserves its preferences
and placement. All **Settings → Time** controls remain available when the bar
widget is disabled. There is no separate Time settings card on the Bar page.
An upgrade carries the former widget seconds choice into the shared preference.
Hiding the widget does not hide or reformat the lock or login clock.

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
settings. Their existing validation and local time-zone behavior are unchanged.

## Unavailable controls

If shared Time preferences are unavailable, reconnect or update the settings
service. A failed save reports an error; the previously saved preference stays
in effect. These controls use the settings service, not the component service;
they do not depend on an enabled bar widget.

For service and configuration help, see [Troubleshooting](troubleshooting.md).
