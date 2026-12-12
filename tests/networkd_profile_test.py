"""Native profile translation and ownership checks without changing system networking."""
import copy
import importlib.machinery
import importlib.util
import tempfile
from pathlib import Path
import unittest
from unittest.mock import patch

source = Path(__file__).resolve().parents[1] / "src/network/hyprshelld-network-profile"
loader = importlib.machinery.SourceFileLoader("native_profile", str(source))
spec = importlib.util.spec_from_loader(loader.name, loader)
profile = importlib.util.module_from_spec(spec)
loader.exec_module(profile)


class NetworkdProfileTest(unittest.TestCase):
    initial = """[Match]
Name=en*
[Network]
DHCP=ipv4
IPv6AcceptRA=no
LinkLocalAddressing=ipv6
Domains=lan.example
DNS=192.0.2.53
[DHCPv4]
RouteMetric=300
[Link]
RequiredForOnline=no
"""
    identity = {"name": "wlan0", "path": "pci-0000:02:01.0", "ssid": "Home network",
                "mac": "02:00:00:00:01:02", "device": "/sys/devices/pci"}

    def test_scoped_match_and_unrelated_options(self):
        config, _, _ = profile.decode(self.initial)
        self.assertEqual(config["ipv4"]["method"], "auto")
        config["ipv4"].update(method="manual", addresses=["192.0.2.10/24"], gateway="192.0.2.1",
                              routes=["10.0.0.0/8 via 192.0.2.2 metric 12"], autoDns=False)
        config["ipv6"].update(method="manual", addresses=["2001:db8::10/64"], gateway="fe80::1",
                              routes=["2001:db8:fe::/64 metric 10"], dns=["2001:db8::53"])
        result = profile.render(self.identity,self.initial,config)
        self.assertEqual(profile.decode(result)[0],config)
        for field in ('Name=wlan0','SSID="Home network"','Path=pci-0000:02:01.0',
                      'PermanentMACAddress=02:00:00:00:01:02', 'Domains=lan.example',
                      'RouteMetric=300', 'RequiredForOnline=no'):
            self.assertIn(field, result)
        self.assertNotIn("Name=en*", result)

    def test_dns_change_keeps_ra_only_mode(self):
        source = "[Network]\nDHCP=no\nIPv6AcceptRA=yes\n"
        config, _, _ = profile.decode(source)
        config["ipv6"]["dns"] = ["2001:db8::1"]
        config["ipv6"]["autoDns"] = False
        result = profile.render(self.identity,source,config)
        self.assertEqual(profile.decode(result)[0],config)
        self.assertIn("DHCP=no",result)
        self.assertIn("IPv6AcceptRA=yes",result)

    def test_advanced_route_is_preserved_by_refusing_adoption(self):
        with self.assertRaises(profile.ProfileError):
            profile.decode(self.initial+"[Route]\nDestination=10.0.0.0/8\nTable=99\n")

    def test_link_domains_roundtrip_and_older_editor(self):
        config, _, _ = profile.decode(self.initial + "[Network]\nDomains=\nDomains=private.test ~.\n")
        self.assertEqual(config["linkDomains"], ["private.test", "~."])
        config["linkDomains"] = ["~internal.test", "search.test"]
        result = profile.render(self.identity, self.initial, config)
        self.assertEqual(profile.decode(result)[0], config)
        del config["linkDomains"]
        legacy = profile.render(self.identity, result, config)
        self.assertEqual(profile.decode(legacy)[0]["linkDomains"], ["~internal.test", "search.test"])
        for value in ["bad domain", "~", "escape\n[Match]", "a..test"]:
            with self.subTest(value=value), self.assertRaises(profile.ProfileError):
                profile.render(self.identity, result, dict(config, linkDomains=[value]))

    def test_dropin_can_reset_dns_and_addresses(self):
        config, _, _ = profile.decode(
            self.initial + "[Network]\nDNS=\nDNS=192.0.2.55\nAddress=198.51.100.8/24\nAddress=\n")
        self.assertEqual(config["ipv4"]["dns"],["192.0.2.55"])
        self.assertEqual(config["ipv4"]["addresses"],[])

    def test_malformed_or_conflicting_configuration_rejected(self):
        base, _, _ = profile.decode(self.initial)
        cases = {"addresses": [["2001:db8::10/64"], ["192.0.2.5"]], "dns": [["192.0.2.6\n[Match]"]],
                 "routes": [["10.3.2.1/8 metric 123"],["10.0.0.0/8 via ::1"],["10.0.0.0/8 metric 4294967296"]]}
        for key, bad_values in cases.items():
            for value in bad_values:
                with self.subTest(key=key, value=value), self.assertRaises((profile.ProfileError, ValueError)):
                    config = copy.deepcopy(base)
                    config["ipv4"][key] = value
                    profile.profile_values(config)

    def test_cleanup_never_reconfigures_another_ssid_index_or_owner(self):
        original = self.identity
        for outcome in ((dict(original,ssid="Other network"),{"Index":2}),
                        (original,{"Index":8}), profile.ProfileError("New owner")):
            with self.subTest(outcome=outcome), patch.object(profile,"command") as action, patch.object(profile,"link") as link:
                if isinstance(outcome,Exception):
                    link.side_effect = outcome
                else:
                    link.return_value = outcome
                profile.reload_link(original,2)
                action.assert_called_once_with(profile.CTL,"--no-ask-password","--no-reconfigure","reload")

    def test_new_original_dropin_invalidates_the_open_revision(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            source = root/"30-external.network"
            source.write_text(self.initial)
            with patch.object(profile, "DIRECTORIES", (root,)), patch.object(profile, "checked_source", side_effect=lambda p: Path(p).read_text()):
                original, _ = profile.revision([source], self.identity)
                dropin = root/(source.name+".d")
                dropin.mkdir()
                (dropin/"51-admin.conf").write_text("[Network]\nDNS=198.51.100.53\n")
                current, _ = profile.revision([source], self.identity)
            self.assertNotEqual(original, current)

    def test_an_older_timer_cannot_remove_a_newer_trial(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            old, new = "0"*32, "1"*32
            preview = root/"trial.network"
            preview.write_text(profile.trial_header(new) + self.initial)
            (root/old).write_text("{}")
            with patch.object(profile,"STATE",root), patch.object(profile,"filenames",return_value=(preview,root/"saved.network")), patch.object(profile,"checked_source",side_effect=lambda p: p.read_text()), patch.object(profile,"reload_link") as action:
                profile.discard(old,{"identity":self.identity})
                action.assert_not_called()
            self.assertTrue(preview.is_file())
            self.assertFalse((root/old).exists())

    def test_wifi_name_matches_one_literal_ssid(self):
        for ssid in ('Home & Office, 5G', 'Café ☕', "Jo's Wi-Fi", 'A "test" AP'):
            with self.subTest(ssid=ssid):
                self.assertEqual(profile.ssid_pattern(ssid)[1:-1],ssid)
        for ssid in ('!guest', 'Broad*', 'Wi?Fi', 'A[B]', 'a\nb', '\\', ''):
            with self.assertRaises(profile.ProfileError):
                profile.ssid_pattern(ssid)

    def test_old_networkctl_fails_before_reading_or_writing_the_connection(self):
        with patch.object(profile, "command", return_value=b"systemd 261 (261.1)"), patch.object(profile,"link") as link:
            with self.assertRaisesRegex(profile.ProfileError, "262"):
                profile.source_description("eth0")
            link.assert_not_called()
        with patch.object(profile,"command",side_effect=[b"systemd 262",b'{"description":"method Reload() -> ()"}']):
            with self.assertRaisesRegex(profile.ProfileError,"262"):
                profile.require_networkctl()

    def test_identifiers_cannot_be_paths_or_options(self):
        for name in ("../../etc/passwd","--version","eth0\n[Match]","en*"):
            with self.assertRaises(profile.ProfileError):
                profile.safe_name(name)
        for token in ("/etc/hosts","1234","b"*33):
            with self.assertRaises(profile.ProfileError):
                profile.checked_token(token)


if __name__ == "__main__":
    unittest.main()
