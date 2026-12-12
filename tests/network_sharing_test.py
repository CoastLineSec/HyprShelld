import base64
import sys
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory
from unittest.mock import Mock, patch

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "src/network/sharing"))
import common
import hotspot
import tunnels

LOCAL_KEY = base64.b64encode(bytes(range(32))).decode()
PEER_KEY = base64.b64encode(bytes(reversed(range(32)))).decode()
CONFIG = f"""[Interface]
Address = 10.9.0.2/32, fd00::2/128
PrivateKey = {LOCAL_KEY}
DNS = 10.9.0.1
[Peer]
PublicKey = {PEER_KEY}
AllowedIPs = 0.0.0.0/0, ::/0
Endpoint = [2001:db8::1]:51820
PersistentKeepalive = 25
"""


class TunnelImport(unittest.TestCase):
    def test_native_and_nm_settings_agree(self):
        parsed = tunnels.parse(CONFIG)
        self.assertEqual(parsed["peers"][0]["PersistentKeepalive"], 25)
        with patch("pwd.getpwuid", return_value=type("User", (), {"pw_name": "tester"})()):
            nm = tunnels.nm_settings(parsed, "Home", "hswg0")
        self.assertFalse(nm["connection"]["autoconnect"].unpack())
        self.assertTrue(nm["connection"]["permissions"].unpack()[0].startswith("user:"))
        self.assertEqual(nm["ipv4"]["dns-data"].unpack(), ["10.9.0.1"])
        self.assertEqual(nm["ipv6"]["address-data"].unpack()[0]["prefix"], 128)
        self.assertEqual(nm["wireguard"]["peers"].unpack()[0]["allowed-ips"], ["0.0.0.0/0", "::/0"])

    def test_rejects_unsupported_or_ambiguous_config(self):
        for extra in [
            "PostUp = echo hello",
            "Table = 23",
            "FwMark = 1",
            "MTU = -1",
            "Address = fe80::3%eth0/64",
            "PrivateKey = " + LOCAL_KEY,
        ]:
            with self.subTest(extra=extra), self.assertRaises(common.Unavailable):
                tunnels.parse(CONFIG.replace("[Peer]", extra + "\n[Peer]"))
        for replacement in ["bad key", "A" * 43 + "="]:
            with self.assertRaises(common.Unavailable):
                tunnels.parse(CONFIG.replace(PEER_KEY, replacement))
        with self.assertRaises(common.Unavailable):
            tunnels.parse(CONFIG.replace("0.0.0.0/0, ::/0", "0.0.0.0/0, 0.0.0.0/0"))
        with self.assertRaises(common.Unavailable):
            tunnels.parse(CONFIG.replace("[2001:db8::1]:51820", "$(id):23"))
        with self.assertRaises(common.Unavailable):
            tunnels.parse(CONFIG + " " * 65536)

    def test_native_mutation_rechecks_profile_owner(self):
        with (
            patch.object(tunnels, "root", return_value=42),
            patch.object(tunnels, "stored", return_value={"wg-0123456789ab": {"uid": 43}}),
        ):
            for verb in ["up", "down", "forget"]:
                with self.subTest(verb=verb), self.assertRaises(common.Unavailable):
                    tunnels.action({"id": "native:wg-0123456789ab"}, verb)


class HotspotScope(unittest.TestCase):
    def test_forwarding_rules_constrain_both_interfaces_and_subnet(self):
        with patch.object(hotspot, "command") as command:
            for provider in ["nm", "native"]:
                hotspot.guard(
                    "ap-0123456789ab",
                    {"provider": provider, "interface": "wlan0", "uplink": "eth0", "subnet": "10.83.64.0/24"},
                )
                rules = command.call_args.kwargs["data"].decode()
                self.assertIn('iifname "wlan0" oifname "eth0" ip saddr 10.83.64.0/24 accept', rules)
                self.assertIn('iifname "wlan0" drop', rules)
                self.assertIn("ct state established,related accept", rules)
                self.assertEqual("masquerade" in rules, provider == "native")

    def test_invalid_input_cannot_reach_provider(self):
        with patch.object(hotspot, "root", return_value=42), patch.object(hotspot, "adapters") as lookup:
            for iface, password in [
                ("wlan0; echo", "example123"),
                ("wlan0", "short"),
                ("wlan0", "line\nbreak"),
            ]:
                with self.subTest(iface=iface, password=password), self.assertRaises(common.Unavailable):
                    hotspot.start(
                        {"interface": iface, "uplink": "eth0", "ssid": "Home", "password": password}
                    )
            lookup.assert_not_called()

    def test_denied_hotspot_stop_preserves_session(self):
        with (
            patch.object(hotspot, "root", return_value=42),
            patch.object(hotspot, "sessions", return_value={"ap-0123456789ab": {"uid": 43}}),
            patch.object(hotspot, "stop_and_clean") as cleanup,
            self.assertRaises(common.Unavailable),
        ):
            hotspot.stop({"id": "ap-0123456789ab"})
        cleanup.assert_not_called()


class SessionRecovery(unittest.TestCase):
    def test_stop_recovers_a_descriptor_saved_before_service_start(self):
        with (
            TemporaryDirectory() as folder,
            patch.object(common, "RUNTIME", Path(folder)),
            patch.object(common, "instance") as instance,
        ):
            key = "ap-0123456789ab"
            marker = Path(folder) / (key + ".info")
            marker.write_text('{"uid":42}')
            release = Mock()
            common.stop_and_clean(key, release)
            instance.assert_called_once_with(key, "stop")
            release.assert_called_once_with(key, {"uid": 42})
            self.assertFalse(marker.exists())

    def test_failed_cleanup_keeps_the_descriptor_for_retry(self):
        with (
            TemporaryDirectory() as folder,
            patch.object(common, "RUNTIME", Path(folder)),
            patch.object(common, "instance"),
        ):
            key = "wg-0123456789ab"
            marker = Path(folder) / (key + ".info")
            marker.write_text('{"uid":42}')
            release = Mock(side_effect=common.Unavailable("device busy"))
            with self.assertRaises(common.Unavailable):
                common.stop_and_clean(key, release)
            self.assertTrue(marker.exists())


if __name__ == "__main__":
    unittest.main()
