#!/usr/bin/env python3
"""Build the offline time-zone index from the pinned land-only GeoJSON release."""
from collections import defaultdict
import hashlib
import json
import math
from pathlib import Path
import struct
import sys
import zipfile
import zlib

# Timezone Boundary Builder 2026f. See data/timezones/README.md.
DIGEST = "2d160501c844d382233f30b0cd0db2533fe17f93a118a3d38959fe73e3ac20c3"
SCALE = 128
WIDTH = SCALE * 360
HEIGHT = SCALE * 180


def trace_ring(ring, crossings, edges):
    """Record scanline crossings and exclude every cell touched by a boundary."""
    if not ring or ring[0] != ring[-1]:
        raise ValueError("Open polygon")
    x, y = ring[-1]
    x, y = (x + 180) * SCALE, (y + 90) * SCALE
    for lon, lat in ring:
        u, v = (lon + 180) * SCALE, (lat + 90) * SCALE
        x0, y0, x1, y1 = (x, y, u, v) if y <= v else (u, v, x, y)
        x, y = u, v
        slope = (x1 - x0) / (y1 - y0) if y1 != y0 else 0
        for row in range(max(0, math.floor(y0 - 1e-7)), min(HEIGHT, math.floor(y1) + 1)):
            left = x0 if y0 >= row else x0 + slope * (row - y0)
            right = x1 if y1 <= row + 1 else x0 + slope * (row + 1 - y0)
            if left > right:
                left, right = right, left
            edges[row].append((max(0, math.floor(left - 1e-7)), min(WIDTH, math.floor(right) + 1)))
            if y0 <= row + 0.5 < y1:
                crossings[row].append(x0 + slope * (row + 0.5 - y0))


def add_polygon(rows, rings, zone):
    # Even/odd filling handles holes. Mark borders separately so tiny islands,
    # exclusions and thin slivers never inherit the surrounding zone.
    crossings, edges = defaultdict(list), defaultdict(list)
    for ring in rings:
        trace_ring(ring, crossings, edges)
    for y, xs in crossings.items():
        xs.sort()
        for start, end in zip(xs[::2], xs[1::2], strict=True):
            rows[y].extend(((math.floor(start), zone), (math.ceil(end), -zone)))
    for y, spans in edges.items():
        left, right = -1, -1
        for start, end in sorted(spans):
            if start > right:
                if right >= 0:
                    rows[y].extend(((left, 1), (right, -1)))
                left = start
            right = max(right, end)
        rows[y].extend(((left, 1), (right, -1)))


def encode_row(events):
    # Value 1 means a boundary. Overlapping claims stay unassigned.
    active = {}
    spans = bytearray()
    previous = 0
    for x, event in sorted(events):
        if x > previous and len(active) == 1 and 1 not in active:
            spans.extend(struct.pack(">HHH", previous, x, next(iter(active)) - 2))
        key = abs(event)
        active[key] = active.get(key, 0) + (1 if event > 0 else -1)
        if not active[key]:
            del active[key]
        previous = x
    if active:
        raise ValueError("Unbalanced scanline")
    return struct.pack(">H", len(spans) // 6) + spans


def build(archive, output):
    if hashlib.sha256(archive.read_bytes()).hexdigest() != DIGEST:
        raise ValueError("Unexpected GeoJSON archive digest")
    with zipfile.ZipFile(archive) as source:
        features = json.loads(source.read("combined.json"))["features"]
    rows = [[] for _ in range(HEIGHT)]
    names = []
    for item in features:
        geom = item["geometry"]
        if geom["type"] not in ("Polygon", "MultiPolygon"):
            raise ValueError("Unexpected geometry type")
        names.append(item["properties"]["tzid"])
        coords = geom["coordinates"]
        for rings in [coords] if geom["type"] == "Polygon" else coords:
            add_polygon(rows, rings, len(names) + 1)
    data = bytearray(struct.pack(">4sHH", b"TZ01", SCALE, len(names)))
    for name in names:
        data.extend(struct.pack(">I", len(name)) + name.encode("ascii"))
    for row in rows:
        data.extend(encode_row(row))
    output.write_bytes(struct.pack(">I", len(data)) + zlib.compress(data, 9))
    print(f"{len(names)} zones, {len(data)} bytes before compression, {output.stat().st_size} bytes on disk")


if __name__ == "__main__":
    build(Path(sys.argv[1]), Path(sys.argv[2]))
