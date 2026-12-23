#!/usr/bin/env python3
"""Regenerate the Hyprland 0.57.2 scalar catalog from a pinned source checkout.

Run python3 tools/hyprland/extract_catalog_057.py /path/to/Hyprland --check
to verify the checked-in catalog. Without --check, write the generated JSON
to standard output. The previous release and dormant v2 remain independent.
"""

from __future__ import annotations

import argparse
from pathlib import Path
import sys
from typing import Any

import extract_contract as contract


DATA = Path(__file__).resolve().parents[2] / "data/hyprland"
CATALOG = DATA / "config-catalog-057.json"
VERSION = "0.57.2"
COMMIT = "11cbc6c577b84ffb1edf4df3fc5b6128c3ae6947"
REGISTRY_SHA256 = "69a1034940268599338efc67965bd0c1eafbac80640d6b09ef0b6765c2638a0d"
WIKI = "https://wiki.hypr.land/0.57.0/configuring/"
SURFACE_DOCS = {
    "animations": "animations",
    "bindings": "binds",
    "curves": "animations",
    "devices": "devices",
    "environment": "environment-variables",
    "gestures": "binds/gestures",
    "layerRules": "rules/layer-rules",
    "monitors": "monitors",
    "permissions": "advanced-configuration/permissions",
    "submaps": "binds/submaps",
    "windowRules": "rules/window-rules",
    "workspaceRules": "rules/workspace-rules",
}

# These integers have documented modes but no OptionMap in 0.57.2.
PLACEMENT = ("Unconstrained", "Partly on screen", "Fully on screen")
MODES = {
    "misc:float_force_onscreen": PLACEMENT,
    "misc:new_float_force_onscreen": PLACEMENT,
    "scrolling:follow_focus": (
        "Never scroll on focus",
        "Follow focus and always scroll on click",
        "Follow focus when needed",
    ),
}

# Qt and the QML editor both consume these patterns. A curve uses one positive
# step followed by at least two speeds. The scrolling layout clamps widths to
# 0.05–1. Reject out-of-range values before they can be silently clamped.
STEP = r"(?:[1-9][0-9]{0,5}(?:\.[0-9]{1,6})?|0?\.(?=[0-9]*[1-9])[0-9]{1,6})"
SPEED = r"(?:[0-9]{1,6}(?:\.[0-9]{1,6})?|\.[0-9]{1,6})"
WIDTH = r"(?:1(?:\.0+)?|0?\.(?:0[5-9]|[1-9])[0-9]*)"
OUTPUT = r"(?!(?:left|right|up|down|current)$)[A-Za-z][A-Za-z0-9_.-]{0,127}"
TEXT_EDITORS = {
    "input:scroll_points": (
        rf"^(?:{STEP}(?: {SPEED}){{2,}})?$",
        "Choose Custom scroll curve under Acceleration profile. Enter a positive step "
        "and two or more speeds, for example 0.5 0 0.5 1. Leave empty for a flat curve.",
    ),
    "input:tablet:output": (
        rf"^(?:current|{OUTPUT})?$",
        "Enter an output name or current. Leave empty to map across all monitors.",
    ),
    "input:touchdevice:output": (
        rf"^(?:\[\[Auto\]\]|{OUTPUT})?$",
        "Enter an output name. Reset for automatic detection or leave empty to disable it.",
    ),
    "scrolling:explicit_column_widths": (
        rf"^{WIDTH}(?: *, *{WIDTH})*$",
        "Enter comma-separated widths from 0.05 to 1 for the column resize presets.",
    ),
}


def catalog_option(raw: contract.RawOption, previous: dict[str, str]) -> dict[str, Any]:
    path = raw.path
    entry = contract.catalog_record(raw, set())
    entry["since"] = previous.get(path, VERSION)
    entry["writable"] = path != "debug:manual_crash"
    namespace = entry["module"]
    entry["documentation"] = WIKI + (
        f"layouts/{namespace}-layout/" if namespace in {"dwindle", "master", "scrolling"}
        else "core/config-options/"
    )

    if path in MODES:
        labels = MODES[path]
        entry.update(type="enum", control="select")
        entry["constraints"] = {
            "min": 0, "max": len(labels) - 1,
            "choices": [{"label": label, "value": index} for index, label in enumerate(labels)],
        }
    if path == "input:accel_profile":
        # Hyprland applies scroll_points only with a custom motion profile.
        # The equally spaced motion points define a linear response.
        entry["constraints"]["choices"].append({
            "label": "Custom scroll curve", "value": "custom 0.5 0 0.5 1",
        })
    if path in TEXT_EDITORS:
        pattern, description = TEXT_EDITORS[path]
        entry["constraints"]["pattern"] = pattern
        entry["description"] = description
    if path.startswith(("decoration:wobble:", "decoration:blur:", "layers:")) and path not in previous:
        entry["uiTier"] = "advanced"
    notice = contract._extract_member(raw.options_expression, "deprecationNotice")
    if notice:
        entry["description"] = "Deprecated. " + contract._cpp_string(notice)
    return entry


def generate(registry: bytes) -> dict[str, Any]:
    if contract._sha256(registry) != REGISTRY_SHA256:
        raise ValueError(f"{contract.REGISTRY_PATH} does not match v{VERSION} at {COMMIT}")

    base = contract._strict_json((DATA / "config-catalog-v1.json").read_bytes(), "v1 catalog")
    previous = {entry["path"]: entry["since"] for entry in base["options"]}
    raw = contract.extract_raw_options(registry.decode("utf-8"))
    options = [catalog_option(option, previous) for option in sorted(raw, key=lambda x: x.path)]
    paths = {entry["path"] for entry in options}
    if len(options) != 407 or previous.keys() - paths != {"debug:fifo_pending_workaround"}:
        raise ValueError("unexpected scalar inventory change against the 0.56 catalog")

    surfaces = contract._complex_surfaces()
    for surface in surfaces:
        surface["documentation"] = WIKI + "core/" + SURFACE_DOCS[surface["id"]] + "/"
        if surface["id"] == "permissions":
            surface["description"] = "Ordered dynamic permission rules for the supported types and modes."

    return {
        "contractVersion": 1,
        "hyprland": {
            "major": 0, "minor": 57,
            "reviewedVersion": VERSION, "reviewedTag": f"v{VERSION}",
            "reviewedCommit": COMMIT, "repository": contract.REPOSITORY,
            "minimumPatch": 2, "maximumPatch": 2,
        },
        "options": options,
        "complexSurfaces": surfaces,
        "compatibility": {
            "minimumSupported": VERSION,
            "fullyQualified": [VERSION],
            "olderMinor": "migration", "newerMinor": "read-only", "unknownMajor": "unsupported",
        },
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("upstream", type=Path, help="Local Hyprland v0.57.2 source root")
    parser.add_argument("--check", action="store_true", help="Compare against the packaged catalog")
    args = parser.parse_args()
    try:
        result = generate((args.upstream / contract.REGISTRY_PATH).read_bytes())
        payload = contract._json_bytes(result)
        if args.check:
            if payload != CATALOG.read_bytes():
                raise ValueError(f"generated catalog differs from {CATALOG.name}")
            print(f"{len(result['options'])} options · file SHA-256 {contract._sha256(payload)}")
        else:
            sys.stdout.buffer.write(payload)
    except (OSError, ValueError) as error:
        parser.error(str(error))
    return 0


if __name__ == "__main__":
    sys.exit(main())
