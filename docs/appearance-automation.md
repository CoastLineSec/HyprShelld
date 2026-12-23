# Light, dark and Night Light

[User guide](index.md) · [Desktop](desktop.md)

Choose **Settings → Appearance** to change the shell’s colors. Open **Displays & sound → Night Light** to warm or dim the screen. The two can share a schedule, and each works on its own.

## Choose a color mode

<a id="fixed-time-schedules"></a>

Use **Dark** (the default), **Light** or **Automatic**. For automatic changes choose **Desktop** to follow a compatible desktop preference, **Custom schedule** for [fixed times or local sunrise and sunset](desktop/color-schedule.md), or **Night Light** to borrow its automatic schedule. Check **Using Light** or **Using Dark** to see the current result.

## Configure Night Light

Turn on **Night Light**. Lower Kelvin values mean a warmer display. Turn off **Automatic schedule** for a constant temperature, or [adjust the schedule and dimming](desktop/night-light.md). Check **Status → Filter** for the applied temperature.

## Apply the sunset routine

Choose **By time** or **Sunrise & sunset**, check your times or location and select **Apply sunset routine**. This switches on warming, dimming and automatic color changes together.

| When | Display and shell |
| --- | --- |
| 30 minutes before sunset | Start warming from 6500 K. |
| Sunset | Switch to dark mode at 5250 K. Start dimming. |
| 30 minutes after sunset | Reach 4000 K. |
| Two hours after sunset | Reach 80% software brightness. |
| One hour before sunrise | Start restoring brightness. |
| 30 minutes before sunrise | Start returning to the daytime temperature. |
| Sunrise | Switch to light mode at full software brightness. |
| 30 minutes after sunrise | Reach 6500 K. |

Set **Night brightness** to 100% to skip software dimming. This leaves your hardware brightness keys available. Change **Color mode** independently to unlink the theme.

## Control Night Light from the bar

Click the widget to toggle filtering. Right-click or hold for **Warm now**, **Pause** or **Resume schedule**. A temporary override ends at the next change or service restart. Choose **Configure…** in **Desktop & panels → Widgets** to show the temperature.

[Fix location or hyprsunset conflicts](desktop/night-light-help.md) · [Change wallpapers with the theme](wallpaper.md)
