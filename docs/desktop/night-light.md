# Adjust warmth and dimming

[User guide](../index.md) · [Schedules](../appearance-automation.md)

## Configure Night Light

Night Light warms the display through
[hyprsunset](https://wiki.hypr.land/Hypr-Ecosystem/hyprsunset/). The required
software is included in the project's [installation requirements](../installation.md).
Do not run another `hyprsunset` owner alongside this feature.

1. In **Settings → Displays & sound → Night Light**, turn the switch on.
2. Leave **Automatic schedule** on for day/night temperatures, or turn it off
   for a continuous **Filter** temperature.
3. Adjust the temperature sliders. Lower Kelvin values are warmer.
4. Check **Status → Filter** for the applied temperature and **State** for an
   error or pending change.

Temperature sliders save on release or keyboard adjustment. The night/filter
range is 2500–6000 K. Day temperature may range from the selected night value
up to 10000 K. The sliders move in 100 K steps. Night cannot have a higher
Kelvin value than day. Raising night above the current day value also raises
day to match.

### Apply the sunset routine

Choose **Sunrise & sunset** and a location below, or keep **By time** for a
fixed schedule. **Apply sunset routine** turns on Night Light and automatic
scheduling and links **Color mode** to that schedule. It keeps your source,
coordinates and times. Only **Current location** uses GeoClue. If you saved
that choice before turning off automatic scheduling, applying the routine
can request location again.

[Review the full sunset timeline](../appearance-automation.md#apply-the-sunset-routine).

For fixed times, **Dark from** replaces sunset and **Light from** replaces
sunrise. On short nights the curves meet before full dimming. The changes
use the current time, so waking from sleep catches up with the schedule.

Adjust **Night** and **Day** to change the temperature range. **One-hour
warmth transition** centers the blend on each change. Turn it off for the
usual fixed-time switch or solar **Gradual sunset** option. **Night brightness**
sets a software level from 50% to 100% for all displays. Choose 100% to skip
dimming. This leaves hardware backlight settings and brightness keys alone.
Change **Color mode** independently to unlink the theme.

The shell starts its own hyprsunset process with isolated settings. It leaves
your standalone profile untouched. If another hyprsunset is already running,
the shell reports it and leaves it in control.

See [Night Light on the bar](../appearance-automation.md#control-night-light-from-the-bar) for temporary overrides.

### Schedule warming by time

1. Turn on **Automatic schedule** and choose **By time**.
2. Select **Dark from** and **Light from** hours and minutes, including AM/PM
   when using 12-hour time.
3. Each valid changed selection saves with the other saved time. There is no **Apply
   times** button in this card.
4. Adjust **Night** and **Day** temperatures and review **Next change**.

Night Light begins with a 20:00–06:00 schedule, 4000 K at night and 6500 K by
day. The feature itself starts disabled, even though **Automatic schedule**
starts on. Fixed-time scheduling works without a location service.

### Schedule warming by the sun

1. Turn on **Automatic schedule** and select **Sunrise & sunset**.
2. Choose **Current location** for GeoClue, or **Manual coordinates** and
   enter both values, then choose **Use coordinates**.
3. Choose **One-hour warmth transition** for a fixed blend. With it off,
   **Gradual sunset** follows solar elevation. Turn both off for an immediate
   day/night temperature change.
4. Review **Sunrise**, **Sunset**, **Next change** and the applied filter.

**Gradual sunset** is initially on but only affects solar scheduling. It does
not animate the shell palette or a wallpaper transition. Manual coordinates
and location failures behave as described above.

### Use one schedule without warming the display

Keep Night Light's **Automatic schedule** on, set its times or location, and
select **Color mode → Automatic → Night Light**. Leave the Night Light switch
off if you want only the shell and paired wallpapers to change.

Turning the filter off preserves its schedule and temperatures. An automatic
solar Night Light schedule can still request GeoClue while the filter is off,
including when color mode is fixed. To stop that location use, change the
Night Light schedule to **By time** or **Manual coordinates**, or turn off
**Automatic schedule**. Also check whether the custom appearance schedule
uses GeoClue.

### Stop automatic changes or return to defaults

Choose fixed **Light** or **Dark** to stop automatic mode switching. Turn the
Night Light switch off to stop warming and dimming. Turning off **Automatic
schedule** keeps the enabled filter at its night temperature without dimming.

**Reset Night Light** restores the filter and schedule defaults, clears saved
coordinates and ends any override. Color mode keeps its selected source. If it
follows Night Light, it now uses the restored times.
### Initial settings

- Color mode **Dark**, automatic source **Desktop**, dormant custom **Time**
  schedule 18:00/06:00.
- Night Light off, **Automatic schedule** on, **By time** at 20:00/06:00,
  temperatures 4000 K/6500 K, **Gradual sunset** on, **One-hour warmth
  transition** off and **Night brightness** at 100%.
- Both schedules use manual location with no saved coordinates.

Temperature controls require Night Light to be enabled. The compositor's **Reset to defaults** and **Reset colors…** do not
reset these schedules.

[Location and service help](night-light-help.md)
