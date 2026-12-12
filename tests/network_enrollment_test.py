import runpy
import ssl
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

module = runpy.run_path(str(Path(__file__).resolve().parents[1] / "src/network/hyprshelld-iwd-enroll"))
profile = module["profile_text"]


class EnterpriseEnrollment(unittest.TestCase):
    def test_profile_pins_trust_and_asks_for_sign_in(self):
        der = ssl.create_default_context().get_ca_certs(binary_form=True)[0]
        for method, inner in (("peap", "MSCHAPV2"), ("ttls", "Tunneled-PAP")):
            text = profile(method, "auth.example.test", der)
            self.assertIn(f"Phase2-Method={inner}\n", text)
            self.assertIn("ServerDomainMask=auth.example.test\n", text)
            self.assertIn(ssl.DER_cert_to_PEM_cert(der), text)
            self.assertNotIn("Password=", text)
            self.assertIn("AutoConnect=false", text)

    def test_invalid_trust(self):
        for server in ("*", "*.example.test", "test\nEAP-Method=TLS", ""):
            with self.assertRaises(ValueError):
                profile("peap", server, b"untrusted")
        with self.assertRaises(ValueError):
            profile("leap", "auth.example.test", b"x")
        with self.assertRaises((ValueError, ssl.SSLError)):
            profile("ttls", "auth.example.test", b"x")

    def test_atomic_publication(self):
        with tempfile.TemporaryDirectory() as root:
            store = Path(root)
            profile = "example.8021x"
            selected = lambda: profile
            publish = module["publish"]
            publish(store, profile, "first", selected)
            self.assertEqual((store/profile).stat().st_mode & 0o777, 0o600)
            with self.assertRaises(FileExistsError):
                publish(store, profile, "replacement", selected)
            with self.assertRaises(ValueError):
                publish(store, "other.8021x", "stale", selected)
            self.assertEqual((store/profile).read_text(), "first")
            self.assertEqual(list(store.iterdir()), [store/profile])

    def test_network_identity(self):
        self.assertEqual(module["filename"]("../a"), "=2e2e2f61.8021x")
        with patch.dict(module["selected_network"].__globals__, {"owner": lambda name: ":1.1"}):
            with self.assertRaises(ValueError):
                module["selected_network"]({"owner": ":1.9"})


if __name__ == "__main__":
    unittest.main()
