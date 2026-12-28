# Alarm sound, laps and focus sessions

[User guide](../index.md) · [Clock](../clock.md)

## Alarm sound

Select **Alarms → Sound…** to choose Chime, Pulse, a custom WAV or Silent for all alarms. Choose a volume, optionally fade in over 30 seconds, then select **Apply**. **Preview** plays the saved choice for up to five seconds. Clock uses the default audio output and respects system mute and volume. A ringing sound stops after one minute or when dismissed or snoozed.

For custom sounds, choose a local 16-bit PCM WAV file, mono or stereo, 8–48 kHz, between 0.1 and 15 seconds and at most 2 MiB. Clock stores a private copy for playback after a restart. Moving the original file will not affect it.

## If you missed an alert

- Check **Sound…**, the default output and system mute. A ringing alarm banner can return within its first minute after a service restart. After that, open Clock.
- After sleep or shutdown, the service checks overdue timers and shows one outstanding occurrence per missed alarm. It retries pending timer notices if notifications are unavailable.
- Alarms use your system time zone. In spring a skipped time moves forward by the gap. A repeated autumn time rings on its first occurrence. Snooze measures elapsed time.
- Clock stores state under `$XDG_STATE_HOME/hyprshelld/clockd`, usually `~/.local/state/hyprshelld/clockd`.

## Stopwatch

Start the stopwatch and select **Lap** or press **Ctrl+L** to record a split. The list shows both the time since the previous lap and the total at that split. You can record up to 200 laps. Pause to resume later or choose **Reset** to save the run. Closing Clock leaves the stopwatch running. The last 20 saved runs stay on this device. Clearing history requires confirmation and leaves the current run alone.

## World clocks

Select **World clock**. In narrow windows, choose **World** from the section menu. The large clock uses your computer’s time zone. Each city shows its time, day and offset from your computer. Locations with coordinates can also show day and night.

Choose **Add city** or press **Ctrl+F** to search by city or time zone. You can compare up to 24 locations. Click a city to manage the list. Use **Up** and **Down** to reorder it, **Remove** to drop a city or **Analog** to add a small clock face to each entry. Select **Done** or press **Esc** to return to the clocks.

**Saved weather** is off by default. When enabled it shows the latest saved conditions for matching catalog cities while [Weather](../weather.md) is running. An **Out of date** label marks an old reading. Clock does not start Weather, request forecasts or use your current location. If no reading is available, the time still works. If saved clocks cannot be read, editing is disabled to preserve your original list. Check the offline city catalog and reopen Clock.

## Focus

Open **Timer** and select **Focus** in the title bar. In narrow windows, choose **Focus** from the section menu.

Start with four 25-minute rounds separated by five-minute breaks, or set your own plan. Choose 1–180 minutes per round, 1–60 minutes per break and up to 12 rounds. The next interval starts automatically, even with Clock closed. Use **Pause**, **Resume**, **Skip** or **Finish** to adjust the session. **Stop** asks before discarding progress. After a sleep or restart, Clock announces only the latest transition.

**Quiet while focusing** is off by default. When turned on, it hides routine HyprShelld notification banners during active work intervals. Urgent alerts and Clock notices still appear. Normal notification history rules apply. Pausing, taking a break or ending the session brings new banners back without replaying missed ones. This option does not mute other applications or control external notification servers.

## Control Clock from the bar

Use **Date & Time → Clock** in the calendar panel, or open the widget’s right-click menu. Pause a countdown, manage a focus interval, snooze or dismiss an alarm. Hover for the next alarm. If you disable Clock in **Settings → Apps & accounts → Components → Shell Applications**, the regular Date & Time widget remains available.
