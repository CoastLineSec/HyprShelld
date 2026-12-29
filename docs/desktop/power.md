# Power, brightness and Keep Awake

[User guide](../index.md) · [Settings](../settings.md)

Click **Power** on the bar. On a laptop or UPS, the battery gauge opens the same menu. Hover for the current charge or open the menu for time remaining when available.

## Choose what appears in the Power menu

Choose **Power settings** from that menu, or open **Settings → System → Power** and select a placement. Choose which actions appear on this copy. **Hibernate** requires system support. A temporarily blocked action shows the reason.

- **Lock** acts immediately. Other actions ask for confirmation by default. **Cancel** has focus.
- With **Enable automatic locking** and **Lock before sleep** both on, Suspend and Hibernate wait for Hyprland to confirm the lock. Check [Lock & Login](../lock-login.md).
- Log out, Restart and Shut down use hyprshutdown to request that windows close. If restarting requires administrator approval, save your work and use the login screen after signing out.

## Adjust the display or battery

On a laptop with a supported backlight, move **Display brightness** in the Power menu or **Displays & sound → Brightness**. Both follow the [brightness keys](../keyboard-shortcuts.md#use-the-display-brightness-keys).

Power preferences work even when the widget is disabled.

- **Power profile** applies a supported mode across the computer.
- **Battery health** compares current capacity with the design capacity. **Battery charge limit** uses the charging policy built into each supported battery. The percentage appears if the device reports it.
- **Low and critical battery notifications** sends one alert per level each time your laptop or UPS discharges. Charging resets the alerts. Turn the switch off to silence both.

If another notification provider is running, it displays battery warnings
using its own timing. Otherwise HyprShelld shows a low warning for 15 seconds.
A critical warning replaces it and stays until you dismiss it or connect to
power. If the configuration service restarts, an earlier critical warning
may need to be dismissed manually. Accepted alerts are not repeated.

## Keep the desktop awake

Choose **Settings → Apps & accounts → Components → Bar Widgets → Keep Awake → Add to Bar**.
Click the coffee cup to start a session. By default it requests both display
and automatic suspend inhibition for **one hour**. The cup fills when active.
Click again to stop. All bar and frame copies share one session.

Right-click or press and hold the cup to see the current request and remaining
time. Choose **15 minutes**, **30 minutes**, **1 hour**, **2 hours** or
**Until turned off**. Choosing a duration restarts the timer from now using
this widget’s scope. It leaves the saved one-click duration unchanged.

Under **Settings → Desktop & panels → Widgets**, choose **Configure…** next to
Keep Awake. Each widget has its own **Default duration**, **Prevent** and
**Bar display** preferences. Choose **Icon and remaining time** for a
countdown or ∞ for an untimed session. **Restore defaults** returns to the
one-hour, both-actions, icon-only setup.

| Prevent | What the shell requests |
| --- | --- |
| Display sleep | Ask Hyprland to keep the display awake through Wayland. |
| Automatic suspend | Inhibit the automatic idle action configured in systemd-logind. |
| Display sleep + suspend | Request both together. If either is unavailable, the combined session cannot start. |

**Automatic locking can also pause.** Hypridle honors idle inhibitors, so
other actions that share its idle timers can be affected. **Lock** the
desktop yourself before walking away. Manual lock, suspend, hibernate and
shutdown remain available under the usual [lock policy](automatic-locking.md#choose-automatic-locking).
Other programs that ignore inhibition can still turn off displays or request
sleep. Keep Awake does not override laptop lid or critical battery actions.

Fullscreen and auto-hide leave a session running. Locking, removing the last
Keep Awake widget or stopping the bar ends it, including an untimed session.
Timed sessions count time spent asleep. If a request fails, open the panel
to see the reason. A failed replacement leaves the previous session running.
