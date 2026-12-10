# Offline time-zone data

HyprShelld uses the [land index](land.bin) for time-zone lookup. This
modified database is made available under the
[Open Database License 1.0](https://opendatacommons.org/licenses/odbl/1-0/).
It is derived from [Timezone Boundary Builder 2026f](https://github.com/evansiroky/timezone-boundary-builder/releases/tag/2026f),
© [OpenStreetMap contributors](https://www.openstreetmap.org/copyright).
The index contains geographic boundaries. The installed time-zone database
supplies UTC offsets and seasonal rules.

The [index builder](../../tools/build-time-zone-index.py) converts land polygons
into horizontal runs of cells at 1/128 degree resolution. It drops boundary
cells and overlaps. Automatic selection requires a single installed zone
throughout the rectangle enclosing a location's reported accuracy radius.
Coastlines, small islands and border areas can therefore require manual selection.

To rebuild, download the [land-only GeoJSON archive](https://github.com/evansiroky/timezone-boundary-builder/releases/download/2026f/timezones.geojson.zip).
The builder checks its SHA-256 digest
(`2d160501c844d382233f30b0cd0db2533fe17f93a118a3d38959fe73e3ac20c3`).
Run this command from the source root using Python 3.

```sh
python3 tools/build-time-zone-index.py /path/to/timezones.geojson.zip data/timezones/land.bin
```

The visible map uses the [Natural Earth 1:110m land polygons, v5.1.2](https://github.com/nvkelso/natural-earth-vector/blob/v5.1.2/geojson/ne_110m_land.geojson),
rounded to tenths of a degree. This [public-domain cartography](https://www.naturalearthdata.com/about/terms-of-use/)
is used only for drawing the map.
