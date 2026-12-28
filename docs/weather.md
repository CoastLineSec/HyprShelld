# Weather

[User guide](index.md) · [Applications](applications.md)

Open **Weather** from the launcher or run `hyprshelld-weather`. You can use it without an account or API key.

## Get your first forecast

1. Search the offline city list and check the region. For a smaller town, select **Coordinates** and enter decimal degrees.
2. Choose **MET Norway** or **Open-Meteo**, then **Metric** or **Imperial**.
3. Select **Show forecast**. Choose an hour to inspect predicted conditions. **Now** returns to the current reading.

The sky behind the temperature follows the selected forecast hour at the saved place. It uses the provider’s daylight information and the place’s sunrise and sunset estimates. Changing your desktop theme leaves the weather unchanged. High contrast replaces the sky with a plain background.

Weather draws this illustration locally. The hills are decorative. No additional location or image requests are needed. Saved forecasts keep their original conditions and time when you’re offline. The status above the sky shows when the forecast was saved if the time is known.

If you see **No forecast available**, choose **Try again** when you’re online and updates are enabled. **Conditions unavailable** means Weather can show the temperature but has no description of the sky.

Select a day in the forecast to open its detailed graph. Choose a measurement and drag across the graph or use the arrow keys to inspect a time. For maps, alerts and other views, use **…** in the title bar. Scroll down in **Overview** for precipitation, air pressure, the last update and the data source.

Choosing **Use approximate location…** requests a single city-level position through GeoClue. Weather rounds it to a tenth of a degree for your review. After confirmation the provider receives coordinates and sees your IP address.

Forecasts use the place’s local time. Alerts, air quality and Explore use the computer’s time zone. Check each interval. Missing rain probability means the estimate is unavailable.

## Use several locations

Select the magnifying glass or press **Ctrl+,** to open Weather settings. Save up to 16 places with **Apply**. Use **Saved places** to reorder, switch or remove cities. Removing a place deletes its saved forecasts.

Add **Weather** to the [bar](bar.md) and choose a saved city for each widget or follow the active location. Selecting an hour opens the app at that place and time. If you remove a pinned city, pick a replacement in the widget settings.

## More to explore

- [Read maps, weather alerts and air quality](apps/weather-maps.md)
- [Choose providers, control requests and clear the cache](apps/weather-data.md)
- [Compare conditions in Clock](apps/clock-tools.md#world-clocks)
