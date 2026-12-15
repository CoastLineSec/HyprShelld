# Appearance automation and Night Light

[User guide](index.md) · [Settings basics](settings.md)

Open **Settings → Appearance** to choose light or dark mode, switch it on a
schedule, or warm the display after dark. These controls work independently:

| Feature | What it changes |
| --- | --- |
| **Color mode** and **Automatic switching** | Which light/dark palette HyprShelld uses, and which image an appearance-following wallpaper selects. |
| [Colors](colors.md) | The actual colors inside both palettes. |
| [Wallpaper](wallpaper.md) | Images, display assignments, rotation and transitions. |
| **Night Light** | Color temperature and software dimming through `hyprsunset`. |

Scheduling does not change compositor blur, opacity, borders or animation
settings. You can use a dark shell without a warm display, or have both follow
one schedule. No compositor takeover is needed for these appearance choices.

Mode and schedule controls save independently of the compositor's Appearance
draft. You do not use the page's compositor Save button for them. Watch the
card's status for a save failure; see [Settings basics](settings.md).

## Choose a color mode

In **Color mode**, select **Light** or **Dark** for a fixed appearance. **Dark**
is the initial setting. Changing mode saves immediately and keeps your automatic
source and schedule available for later.

Select **Automatic** to show **Automatic switching**, then choose:

- **Desktop** to follow the supported desktop appearance preference. This is
  the initial automatic source and needs no location or clock schedule.
- **Custom schedule** to use your own fixed times or local sunrise and sunset.
- **Night Light** to share Night Light's automatic day/night schedule. Its
  **Automatic schedule** must be on, but the display-warming switch may stay off.

Source and schedule-method choices save when selected. **Using Light** or
**Using Dark** reports the effective mode, not just the requested source.
Scheduled modes also show the next change and solar times when available.

Settings, the shell and appearance-following wallpapers share this mode.
Scheduled mode changes continue after you close Settings while the background
configuration service is running. Changing mode does not enable wallpaper
management or Night Light.

### Fixed-time schedules

1. Select **Automatic → Custom schedule**.
2. Under **Custom schedule method**, choose **Time**.
3. Choose distinct **Dark from** and **Light from** hours and minutes.
   For example, use 6 PM and 6 AM for dark evenings and light mornings.
4. Choose **Apply times** and check the effective-mode badge and next change.

Selectors follow your shared [12/24-hour preference](time.md) and may cross midnight.
The default custom appearance times are 18:00 and 06:00. Both fields are saved
together; entering the same time for both is rejected.

Schedules follow the machine's local time zone and daylight-saving rules.
During a repeated autumn hour, the first occurrence is used. A time in a
skipped spring interval moves forward by the length of the gap. If this
puts both changes at the same instant, the later scheduled time determines
the result. For example, if 02:30 moves to 03:30 and the other change is
already set for 03:30, the 03:30 choice wins.

After sleep or a change to the clock or time zone, the service checks which
mode applies now. It skips missed transitions and works with Settings closed.

### Sunrise and sunset schedules

1. Select **Automatic → Custom schedule → Sunrise & sunset**.
2. Choose a **Location source**:

   - **GeoClue** uses the system location service and may request permission.
   - **Manual** uses the latitude and longitude you enter. Choose **Apply
     location** to save the pair.

3. Check the sunrise, sunset, next change and effective-mode status.

Latitude must be between −90 and 90; longitude between −180 and 180. Use plain
decimal coordinates such as `40.7128` and `-74.0060`. The pair `0, 0` is a valid
location, not a way to clear it. **Clear location** removes the saved manual
location from use; choosing a solar schedule without a usable location shows
an explanation instead of inventing sunrise and sunset.

The same solar choices exist in Night Light, with different visible labels:
**Current location** / **Manual coordinates**, **Use coordinates** and **Clear**.
The two schedules have separate saved manual coordinates and do not overwrite
one another.

Solar calculations run locally. Manual coordinates are saved in your local
HyprShelld preferences; a GeoClue result is used for scheduling without being
copied into the manual fields. HyprShelld does not make its own IP-geolocation
or weather requests. Check GeoClue and its configured providers' privacy
settings separately; a local solar calculation is not a no-network guarantee
for obtaining a location. Use manual coordinates to avoid that dependency.

At extreme latitudes, there may be no sunrise or sunset on a date. HyprShelld
reports the missing transition and uses the calculated polar-day or polar-night
state. It does not invent a daily transition.

### Desktop preference compatibility

If **Automatic → Desktop** stays dark, first try explicit **Light**. A light
Qt widget palette alone is not a reliable desktop light-mode preference.

The shared desktop observer supports a session environment with
`XDG_CURRENT_DESKTOP=Hyprland` and an explicit
`QT_QPA_PLATFORMTHEME=xdgdesktopportal` (`flatpak` and `snap` are accepted
aliases). It follows the light/dark preference of an already running desktop
portal, including later preference changes. It does not start that portal.

Generic Qt and the checked qt6ct configuration supply no usable shared
preference. Other theme selectors, selector lists or desktop combinations
also use the dark fallback. A missing portal or an unspecified/invalid portal
preference resolves to dark. Use **Light**, **Dark** or **Custom schedule** in
those environments rather than changing unrelated Qt styling to force a mode.

When the shared configuration service is unavailable or incompatible, visible
HyprShelld applications use their local fallback: an available fixed-mode choice
still wins, otherwise automatic mode uses the local schedule or Qt preference.
Paired wallpaper automation waits for shared mode information. If a selected
schedule has no usable result, automatic appearance falls back to the desktop preference, then
dark; the schedule card still reports the problem.

## Configure Night Light

Night Light warms the display through
[hyprsunset](https://wiki.hypr.land/Hypr-Ecosystem/hyprsunset/). The required
software is included in the project's [installation requirements](installation.md).
Do not run another `hyprsunset` owner alongside this feature.

1. In the **Night Light** card, turn the switch on.
2. Leave **Automatic schedule** on for day/night temperatures, or turn it off
   for a continuous **Filter** temperature.
3. Adjust the temperature sliders. Lower Kelvin values are warmer.
4. Check **Status → Filter** for the applied temperature and **State** for an
   error or pending change.

Temperature sliders save on release or keyboard adjustment. The night/filter
range is 2500–6000 K; day temperature may range from the selected night value
up to 10000 K. The sliders move in 100 K steps. Night cannot have a higher
Kelvin value than day; raising night above the current day value also raises
day to match.

### Apply the sunset routine

Choose **Sunrise & sunset** and a location below, or keep **By time** for a
fixed schedule. **Apply sunset routine** turns on Night Light and automatic
scheduling and links **Color mode** to that schedule. It keeps your source,
coordinates and times. Only **Current location** uses GeoClue. If you saved
that choice before turning off automatic scheduling, applying the routine
can request location again.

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

See [Night Light on the bar](bar.md#control-night-light) for temporary overrides.

### Schedule warming by time

1. Turn on **Automatic schedule** and choose **By time**.
2. Select **Dark from** and **Light from** hours and minutes, including AM/PM
   when using 12-hour time.
3. Each valid changed selection saves with the other saved time; there is no **Apply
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
**Automatic schedule**; also check whether the custom appearance schedule
uses GeoClue.

### Stop automatic changes or return to defaults

Choose fixed **Light** or **Dark** to stop automatic mode switching. Turn the
Night Light switch off to stop warming and dimming. Turning off **Automatic
schedule** keeps the enabled filter at its night temperature without dimming.

**Reset Night Light** restores the filter and schedule defaults, clears saved
coordinates and ends any override. Color mode keeps its selected source. If it
follows Night Light, it now uses the restored times. Initial settings include

- Color mode **Dark**, automatic source **Desktop**, dormant custom **Time**
  schedule 18:00/06:00.
- Night Light off, **Automatic schedule** on, **By time** at 20:00/06:00,
  temperatures 4000 K/6500 K, **Gradual sunset** on, **One-hour warmth
  transition** off and **Night brightness** at 100%.
- Both schedules use manual location with no saved coordinates.

Temperature controls require Night Light to be enabled. The compositor's **Reset to defaults** and **Reset colors…** do not
reset these schedules.

## Location failures

**Finding your location…** means a request is underway. If the card reports
permission denied, unavailable service or an unusable result:

1. Check that the optional Arch `geoclue` package and your location provider
   are available, and allow access if your desktop asks for permission.
2. Choose **Retry location** in the affected card. This can ask for permission
   again; a request already underway is not duplicated.
3. Use manual coordinates or fixed times if you do not want system location.

Permission denial or a request stopped by the location service does not cause
repeated authorization prompts. Other failures use a bounded four-attempt
retry sequence. An explicit retry does not change saved schedules and updates
both schedules currently using GeoClue. It does not copy a result into the
manual fields.

Without a usable automatic Night Light schedule, the filter is not applied;
its saved temperatures and enabled choice remain available for repair. Mode
switching reports its own schedule status separately from a filter failure.

<a id="runtime-ownership-and-upstream-boundary"></a>

## Avoid conflicts with another Night Light app

HyprShelld starts `hyprsunset` only when the filter needs to run and no other
process with that name is running for the same user. An existing owner produces
**Managed by another hyprsunset session**; HyprShelld does not take it over,
stop it or change its temperature. Stop the other owner using whatever started
it before asking HyprShelld to manage the filter.

If you deliberately want HyprShelld to replace an enabled standalone systemd
user service, inspect it first:

```sh
systemctl --user status hyprsunset.service
```

Only if this is the owner you intend to stop, disable that service:

```sh
systemctl --user disable --now hyprsunset.service
```

This command does not stop a copy launched by another shell or a compositor
startup command. Remove its startup action through the owning configuration
instead of killing unrelated processes.

Disabling Night Light requests a neutral display transform and stops only the
process HyprShelld started. HyprShelld calculates its own schedules and does
not replace `~/.config/hypr/hyprsunset.conf`. Failed temperature application is
reported separately from mode scheduling; it does not rewrite your saved choices.

Night Light belongs to the shell configuration service. Closing Settings
leaves that service running. Stopping the shell also stops its Night Light
worker. Starting the shell again resumes previously enabled schedules. To
keep Night Light off across shell starts, turn it off in Settings. See [Managing HyprShelld](managing.md).

## Required software

The current package targets `hyprsunset` 0.4.0 with Hyprland 0.56.2. It requires
`hyprsunset`, `hyprctl` from the `hyprland` package, and `pgrep` from `procps-ng`
to check for an existing owner. An incompatible or unavailable executable can
still produce a runtime error even if Settings opens.

`geoclue` is optional. Manual coordinates and fixed times work without it.
Missing `hyprsunset` disables Night Light controls, while independent custom
appearance scheduling remains available. See [Installation](installation.md)
for version requirements rather than installing arbitrary replacements.

Return to the [User Guide](index.md), [Appearance](appearance.md),
[Colors](colors.md) or [Wallpaper](wallpaper.md).
