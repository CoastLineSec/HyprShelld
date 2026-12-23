"""Keep the published structural schema aligned with the native exception."""
from copy import deepcopy
from itertools import permutations
import json
from pathlib import Path
import unittest

from jsonschema import Draft202012Validator


ROOT = Path(__file__).resolve().parents[1]
COMPONENTS = ROOT / "data/components"
SCHEMA = json.loads((ROOT / "interfaces/components/v1/manifest.schema.json").read_text())
MANIFESTS = {
    "calendard": json.loads((COMPONENTS / "io.github.coastlinesec.hyprshelld.calendard/manifest.json").read_text()),
    "emaild": json.loads((COMPONENTS / "io.github.coastlinesec.hyprshelld.emaild/manifest.json").read_text()),
    "contactsd": json.loads((COMPONENTS / "io.github.coastlinesec.hyprshelld.contactsd/manifest.json").read_text()),
    "files": json.loads((COMPONENTS / "io.github.coastlinesec.hyprshelld.files/manifest.json").read_text()),
    "notepadd": json.loads((COMPONENTS / "io.github.coastlinesec.hyprshelld.notepadd/manifest.json").read_text()),
    "weatherd": json.loads((COMPONENTS / "io.github.coastlinesec.hyprshelld.weatherd/manifest.json").read_text()),
    "clockd": json.loads((COMPONENTS / "io.github.coastlinesec.hyprshelld.clockd/manifest.json").read_text()),
    "calculatord": json.loads((COMPONENTS / "io.github.coastlinesec.hyprshelld.calculatord/manifest.json").read_text()),
}


class CalendardManifestSchemaTest(unittest.TestCase):
    def test_shipped_manifests_validate(self):
        Draft202012Validator.check_schema(SCHEMA)
        validator = Draft202012Validator(SCHEMA)
        for path in COMPONENTS.glob("*/manifest.json"):
            with self.subTest(path=path.name):
                validator.validate(json.loads(path.read_text()))

    def test_native_executable_exception_is_identity_scoped(self):
        validator = Draft202012Validator(SCHEMA)
        for application, original in MANIFESTS.items():
            for change in ("id", "type", "entrypoint", "arguments", "factory", "origin"):
                manifest = deepcopy(original)
                if change == "id":
                    manifest["id"] = f"org.example.{application}"
                elif change == "type":
                    manifest["type"] = "shell-service"
                elif change == "origin":
                    manifest["origin"] = "system"
                else:
                    manifest["runtime"][change] = {
                        "entrypoint": "other-executable", "arguments": ["--other"],
                        "factory": "arbitrary",
                    }[change]
                with self.subTest(application=application, change=change):
                    self.assertFalse(validator.is_valid(manifest))

    def test_protected_id_cannot_select_the_other_application_executable(self):
        validator = Draft202012Validator(SCHEMA)
        for application, other in permutations(MANIFESTS, 2):
            manifest = deepcopy(MANIFESTS[application])
            manifest["id"] = MANIFESTS[other]["id"]
            with self.subTest(application=application, claimed_identity=other):
                self.assertFalse(validator.is_valid(manifest))

    def test_third_party_process_still_requires_payload_path(self):
        manifest = deepcopy(MANIFESTS["calendard"])
        manifest["id"] = "org.example.calendar"
        manifest["runtime"]["entrypoint"] = "payload/calendar"
        Draft202012Validator(SCHEMA).validate(manifest)


if __name__ == "__main__":
    unittest.main()
