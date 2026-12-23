# Clock

Open **Clock** from the launcher. If it is disabled, enable it under **Settings → Components → Shell Applications**. The window follows your desktop appearance and [time format](time.md).

## Timers

Enter hours, minutes and seconds or select a preset. Give the timer an optional label and choose **Start timer**. You can run up to 64 timers, from one second to 99 hours, 59 minutes and 59 seconds. Select a timer to pause, resume, restart or remove it. **Ctrl+N** focuses the label for a new timer.

You can close the window. The Clock service keeps running in your shell session. A completion banner omits labels, and finished timers stay in Clock until dismissed or restarted. Simultaneous completions can share a banner. If notification delivery is unavailable, Clock retries while the timer is still pending.

Timers count time spent asleep. Closing the shell or switching off the computer stops alert delivery. When the enabled service starts again, it recovers timers and checks for overdue completions. Clock does not wake the machine. Paused timers keep their remaining time. Saved state stays on this device under `$XDG_STATE_HOME/hyprshelld/clockd` (normally `~/.local/state/hyprshelld/clockd`).
