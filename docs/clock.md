# Clock

Open **Clock** from the launcher. If it is disabled, enable it under **Settings → Components → Shell Applications**. The window follows your desktop appearance and [time format](time.md).

## Timers

Enter hours, minutes and seconds or select a preset. Give the timer an optional label and choose **Start timer**. You can run up to 64 timers, from one second to 99 hours, 59 minutes and 59 seconds. Select a timer to pause, resume, restart or remove it. **Ctrl+N** focuses the label for a new timer.

You can close the window. The Clock service keeps running in your shell session. A completion banner omits labels, and finished timers stay in Clock until dismissed or restarted. Simultaneous completions can share a banner. If notification delivery is unavailable, Clock retries while the timer is still pending.

Timers count time spent asleep. Closing the shell or switching off the computer stops alert delivery. When the enabled service starts again, it recovers timers and checks for overdue completions. Clock does not wake the machine. Paused timers keep their remaining time. Saved state stays on this device under `$XDG_STATE_HOME/hyprshelld/clockd` (normally `~/.local/state/hyprshelld/clockd`).

## Alarms

Open **Alarms** and choose a local time. Leave the repeat days empty for a one-time alarm, or choose the weekdays when it should repeat. Each alarm can be edited, switched off or removed independently. Clock follows the system time zone. In the spring daylight-saving gap, an unavailable time moves forward by the length of the gap. A time repeated in autumn rings on its first occurrence.

Use **Snooze 9 min** or **Dismiss** in Clock or the alarm notification. If the Clock or notification service restarts, an active alarm banner returns for the remainder of its original minute. After the banner expires, you can still manage the alarm in Clock. Snooze measures elapsed time. Dismissing a repeating alarm keeps its next occurrence. After a long sleep or shutdown Clock shows one outstanding occurrence per missed alarm. It cannot deliver alerts while the session is stopped.

## Alarm sound

Select **Alarms → Sound…** to choose Chime, Pulse, a custom WAV or Silent for all alarms. Choose a volume, optionally fade in over 30 seconds, then select **Apply**. **Preview** plays the saved choice for up to five seconds. Clock uses the default audio output and respects system mute and volume. A ringing sound stops after one minute or when dismissed or snoozed.

For custom sounds, choose a local 16-bit PCM WAV file, mono or stereo, 8–48 kHz, between 0.1 and 15 seconds and at most 2 MiB. Clock stores a private copy for playback after a restart. Moving the original file will not affect it.

## Stopwatch

Start the stopwatch and select **Lap** or press **Ctrl+L** to record a split. The list shows both the time since the previous lap and the total at that split. You can record up to 200 laps. Pause to resume later or choose **Reset** to save the run. Closing Clock leaves the stopwatch running. The last 20 saved runs stay on this device. Clearing history requires confirmation and leaves the current run alone.

## World clocks

Select **World** and search for a city or time zone. You can compare up to 24 locations. **Up** and **Down** change their order. Choose **Analog** to add clock faces. Each card compares the local date and offset with your computer. Locations with coordinates can also show day and night.

**Saved weather** is off by default. When enabled it shows the latest saved conditions for matching catalog cities while Weather is running. An **Out of date** label marks an old reading. Clock does not start Weather, request forecasts or use your current location. If no reading is available, the time still works. If saved clocks cannot be read, editing is disabled to preserve your original list. Check the offline city catalog and reopen Clock.

## Focus

Start with four 25-minute rounds separated by five-minute breaks, or set your own plan. Choose 1–180 minutes per round, 1–60 minutes per break and up to 12 rounds. The next interval starts automatically, even with Clock closed. Use **Pause**, **Resume**, **Skip** or **Finish** to adjust the session. **Stop** asks before discarding progress. After a sleep or restart, Clock announces only the latest transition.

**Quiet while focusing** is off by default. When turned on, it hides routine HyprShelld notification banners during active work intervals. Urgent alerts and Clock notices still appear. Normal notification history rules apply. Pausing, taking a break or ending the session brings new banners back without replaying missed ones. This option does not mute other applications or control external notification servers.

## Date & Time on the bar

Right-click the Date & Time widget or focus it and press **Shift+F10** or the **Menu** key. You can also choose **Clock** in the calendar panel. Your normal primary click stays the same.

Start a one-, five- or fifteen-minute timer, pause or resume a countdown, dismiss finished timers, manage a focus interval, or snooze or dismiss a ringing alarm. **Open Clock** brings up the full application. The bar shows the nearest active countdown and includes the next alarm in its tooltip. Personal timer and alarm names stay inside Clock. Turning off Clock in Settings leaves the usual Date & Time widget available.
