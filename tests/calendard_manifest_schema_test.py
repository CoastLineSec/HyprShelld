"""Keep the published structural schema aligned with the native exception."""
from copy import deepcopy
import json
from pathlib import Path
import unittest

from jsonschema import Draft202012Validator


ROOT = Path(__file__).resolve().parents[1]
COMPONENTS = ROOT / "data/components"
SCHEMA = json.loads((ROOT / "interfaces/components/v1/manifest.schema.json").read_text())
MANIFEST = json.loads((COMPONENTS / "io.github.coastlinesec.hyprshelld.calendard/manifest.json").read_text())


class CalendardManifestSchemaTest(unittest.TestCase):
    def test_shipped_manifests_validate(self):
        Draft202012Validator.check_schema(SCHEMA)
        validator = Draft202012Validator(SCHEMA)
        for path in COMPONENTS.glob("*/manifest.json"):
            with self.subTest(path=path.name):
                validator.validate(json.loads(path.read_text()))

    def test_native_executable_exception_is_identity_scoped(self):
        validator = Draft202012Validator(SCHEMA)
        for change in ("id", "type", "entrypoint", "arguments", "factory", "origin"):
            manifest = deepcopy(MANIFEST)
            if change == "id":
                manifest["id"] = "org.example.calendar"
            elif change == "type":
                manifest["type"] = "shell-service"
            elif change == "origin":
                manifest["origin"] = "system"
            else:
                manifest["runtime"][change] = {
                    "entrypoint": "other-executable", "arguments": ["--other"],
                    "factory": "arbitrary",
                }[change]
            with self.subTest(change=change):
                self.assertFalse(validator.is_valid(manifest))

    def test_third_party_process_still_requires_payload_path(self):
        manifest = deepcopy(MANIFEST)
        manifest["id"] = "org.example.calendar"
        manifest["runtime"]["entrypoint"] = "payload/calendar"
        Draft202012Validator(SCHEMA).validate(manifest)


if __name__ == "__main__":
    unittest.main()
