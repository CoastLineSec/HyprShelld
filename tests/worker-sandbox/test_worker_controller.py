import hashlib
import json
import unittest
from unittest.mock import Mock

from worker_controller import COMPONENT, COORDINATOR, MANAGER, PROPERTIES, RUNTIME, SYSTEMD, PlanLease, matches_plan


INSTANCE = "95ac87d7-a4df-4fc5-82ab-8dc22438d759"
PACKAGE = "a" * 64


def fixture_plan():
    return {
        "formatVersion": 2, "configurationRevision": 7,
        "instances": {INSTANCE: {"componentId": COMPONENT, "componentType": "bar-widget",
                                 "packageDigest": PACKAGE, "runtime": {"kind": "declarative-v1"}}},
        "layouts": {"bars": {"main": {"regions": {"start": [INSTANCE], "center": [], "end": []}}}},
    }


def serialize(plan):
    data = json.dumps(plan).encode()
    return data, hashlib.sha256(data).hexdigest()


class WorkerLeaseTest(unittest.TestCase):
    def setUp(self):
        self.bus = Mock()
        self.owners = {COORDINATOR: ":1.10", SYSTEMD: ":1.2"}
        self.bus.get_name_owner.side_effect = self.owners.__getitem__
        self.lease = PlanLease(self.bus, INSTANCE, PACKAGE)
        self.bus.call_blocking.side_effect = self.reply
        self.plan = fixture_plan()
        self.peer_pid = self.main_pid = 404
        self.state = "authoritative"
        self.safe_mode = False
        self.unit_state = "active"

    def reply(self, dest, path, iface, method, signature, args, **opts):
        if (iface, method) == (MANAGER, "GetUnit"):
            self.assertEqual(dest, self.owners[SYSTEMD])
            return "/org/freedesktop/systemd1/unit/hyprshelld_2eservice"
        if (iface, method) == (PROPERTIES, "Get"):
            return self.main_pid if args[1] == "MainPID" else self.unit_state
        if method == "GetConnectionUnixProcessID":
            return self.peer_pid
        data, digest = serialize(self.plan)
        self.assertEqual(dest, self.owners[COORDINATOR])
        if (iface, method) == (PROPERTIES, "GetAll"):
            return {"SurfacePlanState": self.state, "SurfacePlanDigest": digest,
                    "SurfacePlanRevision": int(digest[:16], 16), "ThirdPartySafeMode": self.safe_mode}
        self.assertEqual((iface, method), (RUNTIME, "GetSurfacePlan"))
        return data, digest

    def test_unrelated_plan_revision_or_owner_change_expires_lease(self):
        self.lease.verify()
        self.lease.verify()
        self.plan["configurationRevision"] += 1
        with self.assertRaises(ValueError):
            self.lease.verify()
        self.plan["configurationRevision"] -= 1
        self.owners[COORDINATOR] = ":1.45"
        with self.assertRaises(ValueError):
            self.lease.verify()

    def test_requires_active_coordinator_process_and_authoritative_plan(self):
        for field, value in (("peer_pid", 405), ("unit_state", "inactive"),
                             ("state", "retained"), ("safe_mode", True)):
            with self.subTest(field=field):
                before = getattr(self, field)
                setattr(self, field, value)
                with self.assertRaises(ValueError):
                    self.lease.verify()
                setattr(self, field, before)

    def test_rejects_inconsistent_digest_removed_or_ambiguous_placement(self):
        data, digest = serialize(self.plan)
        self.assertTrue(matches_plan(data, digest, INSTANCE, PACKAGE))
        self.assertFalse(matches_plan(data, digest, INSTANCE, "b" * 64))
        self.assertFalse(matches_plan(data, "c" * 64, INSTANCE, PACKAGE))
        self.assertFalse(matches_plan(data, digest, "some-other-instance", PACKAGE))
        regions = self.plan["layouts"]["bars"]["main"]["regions"]
        for start, end in (([], []), ([INSTANCE], [INSTANCE])):
            regions.update(start=start, end=end)
            self.assertFalse(matches_plan(*serialize(self.plan), INSTANCE, PACKAGE))


if __name__ == "__main__":
    unittest.main()
