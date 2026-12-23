# Weather

Open **Weather** from the launcher or select **Weather settings…** under **Settings → Components → Shell Applications**. Enable Weather there if it is disabled.

1. Search for a city in the offline catalog. Check the region before choosing a result. For a smaller town, select **Coordinates** and enter decimal degrees.
2. Choose a provider and **Metric** or **Imperial** units.
3. Choose **Show forecast**. Select an hour to inspect its conditions. Forecast times follow the location’s time zone. Alert, air quality and Explore readings use the computer’s time zone.

To see weather on a monitor, add **Weather** to its [bar](bar.md). Open the widget for current conditions and the forecast. The widget and app share downloads. Missing measurements are unavailable. A missing rain probability does not mean there is no chance of rain.

## Data and privacy

No account or key is required. Searching the catalog stays on the computer. After you confirm, weatherd sends coordinates to the selected provider, which also sees your IP address. Conditions are forecast estimates. Check the update time, especially when returning from sleep.

- [MET Norway](https://api.met.no/weatherapi/locationforecast/2.0/documentation) is the default. Weather uses Locationforecast data from the Norwegian Meteorological Institute under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). Weather converts units and derives daily summaries. Updates are normally at least three hours apart.
- [Open-Meteo](https://open-meteo.com/) provides additional measurements. Its [free hosted service](https://open-meteo.com/en/terms) has request limits and is for noncommercial use. Forecast data is licensed under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). Updates are normally hourly.

Use **Refresh** to check again. Weather reuses a recent response during the provider's refresh interval. Automatic downloads wait on metered networks, low battery and power saver. If a download fails, Weather keeps the last usable forecast and backs off before retrying. It never switches providers automatically.

Use **Settings → Pause updates** in Weather to stop requests. The place, preferences and recent forecast are stored privately under `$XDG_STATE_HOME/hyprshelld/weather` (normally `~/.local/state/hyprshelld/weather`). **Clear cache** removes downloaded forecasts while keeping saved places. Pause first to keep active forecasts from downloading again.

## Use several locations

Save up to 16 places by choosing another city or coordinates in Weather settings and selecting **Apply**. Use **Saved places** to switch, reorder or remove them. Removing a place deletes its saved forecasts.

Select **Use approximate location…** for a single city-level request through GeoClue. Weather rounds the result to a tenth of a degree. Review the coordinates and choose **Apply** or **Show forecast** to use them. If the system cannot provide a location or access is denied, use city search.

Choose a saved place for each Weather widget in bar settings or let it follow the active location. Two widgets can show different cities. If you remove a pinned city, choose a new one in that widget’s settings. Selecting an hour opens the Weather app at that place and hour.

## Inspect a forecast

Select a date to explore up to ten local days where available. Choose a measurement, then drag across the graph or use the arrow keys to inspect a forecast period. Read the interval beside the value. Later periods can span several hours. Day summaries may cover only part of the day. The daily range reflects available forecasts, not observed extremes.

Precipitation amounts cover the indicated period. Probability is the chance of precipitation, not its intensity. A clear-sky UV estimate does not include the effect of clouds.

Sunrise, sunset and moon information are approximate calculations on the computer. Weather uses the selected place’s local time, including daylight saving changes. Near the poles the sun may stay above or below the horizon. Some local dates have no moonrise or moonset.

## U.S. weather alerts

Choose a saved place and open **Alerts**. Enable **National Weather Service alerts** to send that place’s coordinates to [api.weather.gov](https://www.weather.gov/documentation/services-web-alerts). Notifications are a separate choice for each place. The service checks watched places even when Weather is closed. **Pause updates** suspends checks and **Remove** stops watching that place.

Expand a bulletin to read its official wording, instructions and times. The bar marks active alerts. Desktop notifications summarize new or changed alerts and follow the shell’s [lock-screen privacy](lock-login.md) settings. Notifications require the running shell.

Coverage depends on the location. A failed, stale or unavailable feed cannot establish that conditions are safe. Continue to rely on official local emergency channels.

## Explore maps

Open **Maps** in Weather, choose a layer and select **Load from NOAA** or **Load from ECCC**. Pan, zoom or use **Center** to return to the selected place. The map service receives the visible area and requested time. Maps load in the app only. Closing the view stops requests and playback.

- [NOAA MRMS](https://radar.weather.gov/) shows recent radar reflectivity in supported U.S. areas. Read the dBZ scale and frame timestamp. It is not a forecast or a rainfall total. Gaps may indicate missing coverage.
- [Environment and Climate Change Canada](https://eccc-msc.github.io/open-data/en/licence/) provides global GDPS forecasts for temperature, wind speed and one-hour precipitation through GeoMet. The regional RAQDPS surface PM₂.₅ layer shows modeled fine particles over North America. The legend uses the layer’s native units.
- Coastlines and boundaries come from [Natural Earth](https://www.naturalearthdata.com/). They are simplified for orientation.

Check the time and legend before comparing frames. A blank layer does not establish that conditions are clear.

## Air quality and upcoming precipitation

In **Air and rain**, turn on **Update forecasts** for each place you want to monitor. This is separate from the main forecast provider. The place’s coordinates go to Open-Meteo, even if you selected MET Norway for the main forecast. The free service is for noncommercial use.

- [CAMS ENSEMBLE, CAMS Global and Open-Meteo](https://open-meteo.com/en/docs/air-quality-api) supply modeled hourly air quality and pollutant concentrations. US and European indices use different scales. Pollen depends on season and European coverage.
- [Open-Meteo](https://open-meteo.com/en/docs) provides short-range model forecasts in supported parts of North America and Central Europe. The amount belongs to a 15-minute period. It does not predict the exact minute rain will start.
- Optional precipitation notifications look for dry conditions followed by precipitation in the coming hour. After delivery, Weather waits at least two hours before sending another for that place. Updates wait on metered networks, low battery or power saver. These notifications are independent of official weather alerts.

For a street map, open **Explore → Location**. Choose **View map** or **Directions** and review the coordinates. This uses the shared [Maps preference](settings.md#maps). Weather overlays never automatically open a street map.

## Explore coastal conditions, storms and previous years

Select **Explore**, choose a source and press **Load**. Each request is optional. The results are kept in memory for the selected place. The update time shows when Weather downloaded the results.

- **Past years** compares the local date in the previous five years using [Open-Meteo’s ERA5 historical estimates](https://open-meteo.com/en/docs/historical-weather-api). Only matching dates are shown, so leap days can have fewer results. This is a short comparison, not a climate normal.
- **Marine** shows available wave, swell and sea temperature estimates from [Open-Meteo Marine](https://open-meteo.com/en/docs/marine-weather-api). Marine and historical requests send the selected coordinates to Open-Meteo and are subject to its noncommercial free-service terms.
- **Tides** selects a nearby [NOAA CO-OPS](https://tidesandcurrents.noaa.gov/) station within 60 km using its public directory. Weather requests predicted high and low tides for the station. MLLW means mean lower low water. Predictions can differ between nearby waterways. Use official nautical resources for navigation.
- **Tropical storms** checks the [National Hurricane Center](https://www.nhc.noaa.gov/) for active systems in its coverage area. Recent center positions can appear on maps close to the current time. They do not show the forecast cone, storm size or wind field. Follow official advisories for the full forecast.

## World clocks

Add the same catalog city in **Clock → World** and turn on **Saved weather** to show cached conditions while Weather is running. Pausing Weather hides these readings. Automatic locations and custom coordinates are excluded.
