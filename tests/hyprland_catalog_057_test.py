#!/usr/bin/env python3
"""Check the offline catalog. Use --upstream PATH for a per-option source replay."""

from __future__ import annotations

import argparse
import json
from pathlib import Path
import re
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools/hyprland"))
import extract_catalog_057 as generator
import extract_contract as contract


class Catalog057Test(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.payload = generator.CATALOG.read_bytes()
        cls.document = json.loads(cls.payload)
        cls.options = {option["path"]: option for option in cls.document["options"]}
        cls.previous = {
            option["path"]: option
            for option in json.loads((generator.DATA / "config-catalog-v1.json").read_bytes())["options"]
        }

    def test_pinned_inventory(self):
        self.assertEqual(contract._sha256(self.payload),
                         "a59b4c55b47f6e3c0d86100b573f1bdac63b35c7e0b0c05d91aa7c338955742d")
        self.assertEqual(self.document["hyprland"]["reviewedCommit"], generator.COMMIT)
        self.assertEqual(self.document["compatibility"]["fullyQualified"], ["0.57.2"])
        self.assertEqual(len(self.options), 407)
        self.assertEqual(len(self.document["options"]), len(self.options))
        self.assertEqual(list(self.options), sorted(self.options))
        self.assertEqual(self.previous.keys() - self.options.keys(), {"debug:fifo_pending_workaround"})
        self.assertEqual(len(self.options.keys() - self.previous.keys()), 55)
        self.assertEqual({k for k, v in self.options.items() if not v["writable"]}, {"debug:manual_crash"})
        self.assertEqual({s["id"] for s in self.document["complexSurfaces"]}, generator.SURFACE_DOCS.keys())
        for path, option in self.options.items():
            with self.subTest(path=path):
                self.assertEqual(option["id"], contract.option_id(path))
                self.assertEqual(option["module"], contract.output_module(path))
                self.assertEqual(option["luaPath"], contract.lua_path(path))
                self.assertEqual(option["control"], contract.TYPE_CONTROLS[option["type"]])
                self.assertTrue(option["documentation"].startswith(generator.WIKI))
                previous = self.previous.get(path)
                self.assertEqual(option["since"], previous["since"] if previous else generator.VERSION)
                constraints = option["constraints"]
                value = option["default"]
                if "choices" in constraints:
                    self.assertIn(value, [c["value"] for c in constraints["choices"]])
                if "pattern" in constraints:
                    self.assertIsNotNone(re.fullmatch(constraints["pattern"], value))
                if path == "input:tablet:region_size":
                    self.assertEqual(value, [0, 0])
                    self.assertEqual(constraints["min"], [1, 1])
                    continue
                for index, part in enumerate(value if isinstance(value, list) else [value]):
                    for key, check in (("min", self.assertGreaterEqual), ("max", self.assertLessEqual)):
                        if key in constraints:
                            bound = constraints[key]
                            check(part, bound[index] if isinstance(bound, list) else bound)

    def test_source_pinning(self):
        with self.assertRaisesRegex(ValueError, "does not match"):
            generator.generate(b"invalid registry")

    def test_aligned_members_and_trailing_comma(self):
        source = 'MS<Int>("misc:choice", "mode", 0, {.min  = 0, .max = 1, .map   = OptionMap{{"a",0}, {"b",1}, }})'
        raw, = contract.extract_raw_options(source)
        self.assertEqual(contract.source_constraints(raw), {
            "min": 0, "max": 1,
            "choices": [{"label": "a", "value": 0}, {"label": "b", "value": 1}],
        })
        malformed, = contract.extract_raw_options(source.replace('{"b",1}', ''))
        with self.assertRaisesRegex(ValueError, "OptionMap"):
            contract.source_constraints(malformed)

    def test_mode_choices(self):
        for path, count in (("misc:exit_window_retains_fullscreen", 4),
                            ("binds:workspace_back_and_forth", 3),
                            ("scrolling:follow_focus", 3),
                            ("misc:float_force_onscreen", 3),
                            ("misc:new_float_force_onscreen", 3),
                            ("decoration:blur:variant", 11)):
            with self.subTest(path=path):
                self.assertEqual(self.options[path]["type"], "enum")
                choices = self.options[path]["constraints"]["choices"]
                self.assertEqual([x["value"] for x in choices], list(range(count)))
                self.assertEqual(len({x["label"] for x in choices}), count)

    def test_validated_text_editors(self):
        cases = {
            "input:scroll_points": (["", "0.5 0 0.5 1", "1 0 2"], ["0 1 2", "0.0 0 2", "1 1", "a", "1 -1 1"]),
            "input:tablet:output": (["", "current", "DP-1"], ["[[Auto]]", "DP 1", "left"]),
            "input:touchdevice:output": (["", "[[Auto]]", "eDP-1"], ["current", "DP 1"]),
            "scrolling:explicit_column_widths": (["0.05, 0.75, 1", "0.5"], ["", "0.049", "1.1", "0.5,"]),
        }
        for path, (valid, invalid) in cases.items():
            self.assertTrue(self.options[path]["writable"])
            self.assertFalse(self.previous[path]["writable"])
            pattern = self.options[path]["constraints"]["pattern"]
            for value in valid + invalid:
                with self.subTest(path=path, value=value):
                    self.assertEqual(re.fullmatch(pattern, value) is not None, value in valid)

    def test_source_replay(self):
        if not upstream:
            self.skipTest("Pass --upstream PATH to replay the pinned Hyprland source")
        registry = (upstream / contract.REGISTRY_PATH).read_bytes()
        regenerated = generator.generate(registry)
        for option in regenerated["options"]:
            with self.subTest(path=option["path"]):
                self.assertEqual(self.options[option["path"]], option)
        self.assertEqual(contract._json_bytes(regenerated), self.payload)


upstream = None
if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--upstream", type=Path)
    args, remaining = parser.parse_known_args()
    upstream = args.upstream
    unittest.main(argv=[sys.argv[0], *remaining])
