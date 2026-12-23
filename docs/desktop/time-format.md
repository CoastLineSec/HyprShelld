# Time formats and scheduled times

[User guide](../index.md) · [Time](../time.md)

## Choose your time format

1. Open **Time** in the Settings sidebar. You can also choose **Time settings** from the bar clock’s calendar.
2. Choose **12-hour** or **24-hour** under **Hour format**.
3. In 12-hour time, choose **Leading zero** and **Show AM / PM**. These choices
   apply throughout HyprShelld, including the bar. In 24-hour time, hours always
   use two digits, such as `09:41`. Neither of these extra controls is needed.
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
display. A new configuration starts with the system region's hour format.

These preferences are personal. Changing or resetting them leaves the system
defaults alone.
Schedules still run at the same saved local times when you change the display
format. Machine-readable timestamps and durations keep their existing formats.

## Share the hour format with compatible apps

In **Settings → System → Time → Display & region**, turn on **Share time format with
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

## Select a scheduled time

Schedule editors use separate hour and minute choices, plus AM/PM in 12-hour
mode, even if you hide AM/PM in time displays. This keeps morning and evening
unambiguous when editing a schedule. Choose each part. You do not need to type
a format string. Midnight is
**12 AM** and noon is **12 PM**. The order and spelling of the day period follow
your selected region.

[Appearance schedules](color-schedule.md#fixed-time-schedules) save both
times with **Apply times**. Night Light saves each valid selection immediately.
[Wallpaper rotation](../wallpaper.md) remains a draft until you save the wallpaper
settings.

Fixed schedules keep their local times when you travel. For example, a daily
wallpaper change set for 09:00 moves to 09:00 in the new zone. After sleep
or a clock correction, appearance and Night Light use the current time.
Wallpaper rotation combines missed changes into one update. Switching
between 12-hour and 24-hour display leaves these schedules unchanged.

## Unavailable controls

If shared Time preferences are unavailable, reconnect or update the settings
service. A failed save reports an error. The previously saved preference stays
in effect. These controls use the settings service.
They do not depend on an enabled bar widget.

For service and configuration help, see [Troubleshooting](../troubleshooting.md).
