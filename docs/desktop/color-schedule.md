# Schedule light and dark mode

[User guide](../index.md) · [Schedules](../appearance-automation.md)

## Choose a color mode

In **Color mode**, select **Light** or **Dark** for a fixed appearance. **Dark**
is the initial setting. Changing mode saves immediately and keeps your automatic
source and schedule available for later.

Choose **Automatic** and pick a source under **Automatic switching**.

- **Desktop** to follow the supported desktop appearance preference. This is
  the initial automatic source and needs no location or clock schedule.
- **Custom schedule** to use your own fixed times or local sunrise and sunset.
- **Night Light** to share Night Light's automatic day/night schedule. Its
  **Automatic schedule** must be on, but the display-warming switch may stay off.

Source and schedule-method choices save when selected. **Using Light** or
**Using Dark** reports the active mode.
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

Selectors follow your shared [12/24-hour preference](../time.md) and may cross midnight.
The default custom appearance times are 18:00 and 06:00. Both fields are saved
together. Entering the same time for both is rejected.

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
2. Select your **Location source**.

   - **GeoClue** uses the system location service and may request permission.
   - **Manual** uses the latitude and longitude you enter. Choose **Apply
     location** to save the pair.

3. Check the sunrise, sunset, next change and effective-mode status.

Latitude must be between −90 and 90, longitude between −180 and 180. Use plain
decimal coordinates such as `40.7128` and `-74.0060`. The pair `0, 0` is a valid
location. **Clear location** removes the saved manual
location from use. Choosing a solar schedule without a usable location shows
an explanation instead of inventing sunrise and sunset.

Look for these labels when setting up Night Light.
**Current location** / **Manual coordinates**, **Use coordinates** and **Clear**.
The two schedules have separate saved manual coordinates and do not overwrite
one another.

Solar calculations run locally. Manual coordinates are saved in your local
HyprShelld preferences. A GeoClue result is used for scheduling without being
copied into the manual fields. HyprShelld does not make its own IP-geolocation
or weather requests. Check GeoClue and its configured providers' privacy
settings separately. A local solar calculation is not a no-network guarantee
for obtaining a location. Use manual coordinates to avoid that dependency.

At extreme latitudes, there may be no sunrise or sunset on a date. HyprShelld
reports the missing transition and uses the calculated polar-day or polar-night
state. It does not invent a daily transition.

### Desktop preference compatibility

With `XDG_CURRENT_DESKTOP=Hyprland`, **Automatic → Desktop** follows the
light or dark preference from the desktop portal. This works independently
of the Qt theme, including `qtengine` and `hyprqt6engine`. Changing a Qt
application's colors alone leaves the shared mode unchanged.

HyprShelld reads the preference and follows changes without starting the
portal or writing a preference back. If the portal starts later, HyprShelld
picks up its preference then. A missing portal, an unspecified or invalid
preference, or a different or combined desktop name uses the dark fallback.
Choose **Light**, **Dark** or **Custom schedule** to control the mode directly.

When the shared configuration service is unavailable or incompatible, visible
HyprShelld applications use their saved fixed mode if available. Automatic mode falls back to the local schedule or Qt preference.
Paired wallpaper automation waits for shared mode information. If a selected
schedule has no usable result, automatic appearance falls back to the desktop preference, then
dark. The schedule card still reports the problem.
