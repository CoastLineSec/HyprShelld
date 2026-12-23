# Weather

Open **Weather** from the launcher or select **Weather settings…** under **Settings → Components → Shell Applications**. Enable Weather there if it is disabled.

1. Search for a city in the offline catalog. Check the region before choosing a result. For a smaller town, select **Coordinates** and enter decimal degrees.
2. Choose a provider and **Metric** or **Imperial** units.
3. Choose **Show forecast**. Select an hour to inspect its conditions. Times follow the location's time zone.

To see weather on a monitor, add **Weather** to its [bar](bar.md). Open the widget for current conditions and the forecast. The widget and app share downloads. Missing measurements are unavailable. A missing rain probability does not mean there is no chance of rain.

## Data and privacy

No account or key is required. Searching the catalog stays on the computer. After you confirm, weatherd sends coordinates to the selected provider, which also sees your IP address. Conditions are forecast estimates. Check the update time, especially when returning from sleep.

- [MET Norway](https://api.met.no/weatherapi/locationforecast/2.0/documentation) is the default. Weather uses Locationforecast data from the Norwegian Meteorological Institute under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). Weather converts units and derives daily summaries. Updates are normally at least three hours apart.
- [Open-Meteo](https://open-meteo.com/) provides additional measurements. Its [free hosted service](https://open-meteo.com/en/terms) has request limits and is for noncommercial use. Forecast data is licensed under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). Updates are normally hourly.

Use **Refresh** to check again. Weather reuses a recent response during the provider's refresh interval. Automatic downloads wait on metered networks, low battery and power saver. If a download fails, Weather keeps the last usable forecast and backs off before retrying. It never switches providers automatically.

Use **Settings → Pause updates** in Weather to stop requests. The place, preferences and recent forecast are stored privately under `$XDG_STATE_HOME/hyprshelld/weather` (normally `~/.local/state/hyprshelld/weather`). **Forget location** removes the saved place and its forecast.
