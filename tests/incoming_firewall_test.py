"""Check that only a verified socket in an independently managed scope can receive a tag."""

import sys
import unittest
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "src/firewall"))
import incoming_rules as rules

GROUP = "/system.slice/hyprshelld-app-1000-aabbccddeeff001122334455.service"
MARKS = {"home": 829153242}


class IncomingRulesTest(unittest.TestCase):
    def test_scoped_inbound_tcp(self):
        grant = (GROUP, "eth0", "192.0.2.4", 3245, "home")
        text = rules.nft_rules([grant], MARKS)
        classification = next(line for line in text.splitlines() if "socket cgroupv2" in line)
        for clause in [
            'iifname "eth0"',
            "ip daddr 192.0.2.4",
            "tcp dport 3245",
            "tcp dport @leases",
            "flags & (syn|ack) == syn",
            "meta mark 0",
            'level 2 "' + GROUP[1:] + '"',
            "meta mark set 829153242",
        ]:
            self.assertIn(clause, classification)
        self.assertNotIn(" accept", classification)
        self.assertIn("timeout 12s", text)
        self.assertIn("priority 32767", rules.rich("home", 4).replace('="', " ").replace('"', ""))
        self.assertNotIn("3245", rules.rich("home", 4))
        self.assertNotIn("socket cgroupv2", rules.nft_rules([], MARKS))

    def test_unknown_scope_rejected(self):
        foreign = GROUP.replace("/system.slice", "/user.slice")
        with self.assertRaises(ValueError):
            rules.nft_rules([(foreign, "eth0", "192.0.2.4", 3245, "home")], MARKS)

    def test_kernel_inventory(self):
        def sockets(argv):
            lines = (
                (("127.0.0.1:44", GROUP, ""), ("0.0.0.0:100", "/user.slice", ""))
                if "-4" in argv
                else (
                    ("[::]:4431", GROUP, "v6only:0"),
                    ("[::]:4432", GROUP, "v6only:1"),
                    ("[::1]:4433", GROUP, "v6only:1"),
                )
            )
            return "\n".join(
                f"LISTEN 0 64 {addr} *:* ino:4 cgroup:{group} {detail}"
                for addr, group, detail in lines
            )

        with patch.object(rules, "command", sockets):
            found = rules.listeners({GROUP})
        self.assertEqual({(item[1], item[4]) for item in found}, {(4, 4431), (6, 4431), (6, 4432)})
        self.assertTrue(all(item[2].is_unspecified for item in found))

    def test_input_from_root_owned_desktop_entry(self):
        for value in (
            "../../tmp/test.desktop",
            "/usr/share/applications/my.desktop",
            "my.desktop\n",
        ):
            with self.assertRaises(ValueError):
                rules.desktop(value)

    def test_shared_runtime_and_terminals_keep_normal_activation(self):
        for exe in ("python3.14", "env", "bash", "flatpak", "electron38", "gnome-terminal", "kgx"):
            self.assertIsNotNone(rules.SHARED_LAUNCHER.fullmatch(exe))
        self.assertIsNone(rules.SHARED_LAUNCHER.fullmatch("native-receiver"))

    def test_user_files_cannot_be_app_identity(self):
        import tempfile

        with tempfile.NamedTemporaryFile() as user_file, self.assertRaises(ValueError):
            rules.trusted(user_file.name)


if __name__ == "__main__":
    unittest.main()
