# Use an installed widget

[User guide](../index.md) · [Components](../components.md)

## Try the unit converter

Copy the [Unit Converter folder](../../examples/components/unit-converter) into
your plugin inbox. On Arch, the installed example is under
`/usr/share/doc/hyprshelld/examples/components/unit-converter`.
Open **Settings → Apps & accounts → Components**, select **Refresh**, review
**Unit Converter**, then choose **Install component** and **Add to Bar**.

Select **Convert** on the bar or connected frame. Choose Celsius to Fahrenheit
or Fahrenheit to Celsius, enter a temperature, then press **Enter** or choose
**Convert**. For example, 20 °C gives 68 °F. You can enter negative values and
up to three fractional digits, in the range −100,000 through 100,000 for
either input unit.

The shell runs the calculation offline on demand. Closing the panel or
disabling the widget cancels a pending conversion. If the sandbox is
unavailable the panel reports that the conversion could not be completed.

## Choose an area for a widget

Open the widget on the standalone bar or connected frame. Choose **Enter a city
or region**, type the name you want the widget to show, then choose **Save city**.
This works offline. Reopen the widget to see the saved city, change it, or clear
it. The choice belongs to this widget's installed version. Another widget can
have a different city.

To look up your current area, choose **Use my approximate location**.
The shell prompt identifies the third-party plugin by name and ID. Choose
the scope you want.

| Choice | When the widget can ask for an area |
| --- | --- |
| **Allow once** | Once, while this panel is open. The next request asks again. |
| **Allow while using this version** | On an explicit request while the widget is open. Applies to this installed package revision. |
| **Don’t allow** | Further requests are declined until you change the decision. |

Open **Settings → Apps & accounts → Components** and find the installed widget under **Bar
Widgets**. Choose **Revoke access** to clear a remembered allowance, or **Ask
next time** to clear a denial. Another plugin needs its own permission.
Closing the panel or locking the desktop cancels an outstanding request.

Automatic lookup requires the desktop's XDG Location portal, a working location
backend and the offline city list supplied by `gweather-locations` on Arch.
HyprShelld requests city-level accuracy and uses that list to find a nearby
city. The widget receives a label such as **Canberra area**. HyprShelld keeps
the detected result only for the open request. Your saved city remains available
the next time you open the widget.

If you decline access, or the desktop cannot determine a nearby city, you can
still enter one yourself. Widget permissions and the automatic time-zone setting
are independent.

## Add a compatible widget to the bar

Choose **Add to Bar** on a compatible, unplaced data-only widget. This adopts
its installed version, uses default settings for a newly configured widget,
creates an enabled instance, and appends it to the main bar. Existing matching
shared preferences are kept. Repeating the action does not create a duplicate.
Once placed, use the enable switch to hide or show it without losing its
position.

If one preserved instance is in an older inactive layout, **Add to Bar** reuses
that instance. If several preserved instances make the choice ambiguous,
Settings refuses to guess. Review the reported state before continuing.
