# Forecast updates and location privacy

[User guide](../index.md) · [Weather](../weather.md)

## Choose a provider

Searching the catalog stays on the computer. After you confirm, weatherd sends coordinates to the selected provider, which also sees your IP address. Conditions are forecast estimates. Check the update time, especially when returning from sleep.

- [MET Norway](https://api.met.no/weatherapi/locationforecast/2.0/documentation) is the default. Weather uses Locationforecast data from the Norwegian Meteorological Institute under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). Weather converts units and derives daily summaries. Updates are normally at least three hours apart.
- [Open-Meteo](https://open-meteo.com/) provides additional measurements. Its [free hosted service](https://open-meteo.com/en/terms) has request limits and is for noncommercial use. Forecast data is licensed under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). Updates are normally hourly.

## Refresh or pause downloads

Use **Refresh** to check again. Weather reuses a recent response during the provider's refresh interval. Automatic downloads wait on metered networks, low battery and power saver. If a download fails, Weather keeps the last usable forecast and backs off before retrying. It never switches providers automatically.

Use **Settings → Pause updates** in Weather to stop requests. The place, preferences and recent forecast are stored privately under `$XDG_STATE_HOME/hyprshelld/weather` (normally `~/.local/state/hyprshelld/weather`). **Clear cache** removes downloaded forecasts while keeping saved places. Pause first to keep active forecasts from downloading again.

If a city disappears from the offline catalog, Weather keeps its saved location and watches. When it cannot read all your preferences, check the warning and review your places. The next settings change keeps one private copy of the original file, `settings.previous.json`, in the same folder. That copy may contain coordinates. Removing a place deletes the copy.

## Read the graph

Select a date to explore up to ten local days where available. Choose a measurement, then drag across the graph or use the arrow keys to inspect a forecast period. Read the interval beside the value. Later periods can span several hours. Day summaries may cover only part of the day. The daily range covers only the forecasts available for that date.

Precipitation amounts cover the indicated period. Probability tells you how likely precipitation is. Check the amount separately. A clear-sky UV estimate does not include the effect of clouds.

Sunrise, sunset and moon information are approximate calculations on the computer. Weather uses the selected place’s local time, including daylight saving changes. Near the poles the sun may stay above or below the horizon. Some local dates have no moonrise or moonset.

## World clocks

Add the same catalog city in **Clock → World** and turn on **Saved weather** to show cached conditions while Weather is running. Pausing Weather hides these readings. Automatic locations and custom coordinates are excluded.

[See which providers supply maps and alerts](weather-maps.md)
