"""Graphical authentication selection without touching a session or Polkit."""
from pathlib import Path
import subprocess
import tempfile
import unittest


TEMPLATE = (Path(__file__).resolve().parents[1] / "data/login/auth-agent.in").read_text()
START = "--user --no-ask-password --no-block --job-mode=fail start hyprpolkitagent.service"


class AuthenticationSessionTest(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory(prefix="hsd-auth-")
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name)
        self.files = self.root / "files"
        self.units = self.root / "units"
        self.processes = self.root / "processes"
        self.log = self.root / "log"
        self.files.write_text("hyprpolkitagent.service disabled enabled\n")
        self.units.write_text("")
        self.processes.write_text("/usr/bin/ordinary-app\n")
        self.log.touch()
        manager = self.executable("systemctl", """#!/usr/bin/bash
set -eu
[[ $1 == --user && $2 == --no-ask-password ]]
echo "$*" >> log
case "$*" in
    *' list-unit-files '*)
        [[ "$*" == *'*polkit*'* && "$*" == *'*policykit*'* ]]
        cat files ;;
    *' list-units --all '*)
        [[ "$*" == *'*polkit*'* && "$*" == *'*policykit*'* ]]
        cat units ;;
    *' start '*) [[ ! -e refused ]] ;;
    *) exit 2 ;;
esac
""")
        ps = self.executable("ps", """#!/usr/bin/bash
set -eu
[[ $* == "-ww -u $UID -o exe=" ]]
cat processes
""")
        sleep = self.executable("sleep", """#!/usr/bin/bash
set -eu
[[ $1 == 0.05 ]]
echo wait >> waits
if [[ -f publish ]]; then
    touch "$XDG_CONFIG_HOME/hypr/hyprtoolkit.conf"
    echo 'alt-polkit.service loaded active running Alternative' > units
fi
""")
        self.helper = self.executable("agent", TEMPLATE.replace(
            "@HYPRSHELLD_SESSION_SYSTEMCTL@", str(manager)
        ).replace("/usr/bin/ps", str(ps)).replace("/usr/bin/sleep", str(sleep)))

    def executable(self, name, content):
        script = self.root / name
        script.write_text(content)
        script.chmod(0o700)
        return script

    def invoke(self, *args, env=None):
        return subprocess.run([self.helper, *args], env=env or {}, cwd=self.root,
                              capture_output=True, text=True, timeout=6)

    def test_first_login_theme_wait_is_bounded_and_never_blocks_authentication(self):
        env = {"XDG_CONFIG_HOME": str(self.root), "XDG_CURRENT_DESKTOP": "Hyprland"}
        waits = self.root / "waits"
        self.assertEqual(self.invoke("--status", env=env).stdout, "inactive\n")
        self.assertFalse(waits.exists())
        self.assertEqual(self.invoke("--ensure", env=env).returncode, 0)
        self.assertEqual(len(waits.read_text().splitlines()), 20)
        self.assertIn(START, self.log.read_text())
        self.assertFalse((self.root / "hypr").exists())

    def test_first_login_rechecks_providers_and_skips_wait_when_file_exists(self):
        env = {"HOME": str(self.root), "XDG_CURRENT_DESKTOP": "Hyprland"}
        config = self.root / ".config"
        (config / "hypr").mkdir(parents=True)
        (self.root / "publish").touch()
        env["XDG_CONFIG_HOME"] = str(config)
        self.assertEqual(self.invoke("--ensure", env=env).returncode, 0)
        self.assertNotIn(START, self.log.read_text())
        del env["XDG_CONFIG_HOME"]
        self.units.write_text("")
        self.assertEqual(self.invoke("--ensure", env=env).returncode, 0)
        self.assertIn(START, self.log.read_text())
        self.assertEqual((self.root / "waits").read_text(), "wait\n")

    def assert_selection(self, status, start=False):
        self.log.write_text("")
        result = self.invoke("--status")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout, status + "\n")
        self.assertEqual(result.stderr, "")
        self.assertTrue(all(" list-" in line for line in self.log.read_text().splitlines()))
        result = self.invoke("--ensure")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout, "")
        changes = [line for line in self.log.read_text().splitlines() if " list-" not in line]
        self.assertEqual(changes, [START] if start else [])
        return result

    def test_request_only_the_inactive_upstream_service(self):
        self.assert_selection("inactive", start=True)
        self.units.write_text("hyprpolkitagent.service loaded inactive dead Hyprland\n")
        self.files.write_text("hyprpolkitagent.service enabled disabled\n"
                              "plasma-polkit-agent.service disabled enabled\n")
        self.assert_selection("inactive", start=True)
        (self.root / "refused").touch()
        self.assertIn("Could not request", self.assert_selection("inactive", start=True).stderr)

    def test_unit_and_process_for_one_provider_are_counted_once(self):
        self.units.write_text("hyprpolkitagent.service loaded active running Hyprland\n")
        self.assert_selection("hyprland")
        self.processes.write_text("/usr/lib/hyprpolkitagent/hyprpolkitagent\n")
        self.assert_selection("hyprland")
        self.units.write_text("")
        self.assert_selection("hyprland")
        self.processes.write_text("/usr/lib/hyprpolkitagent/hyprpolkitagent\n"
                                  "/usr/lib/polkit-gnome/polkit-gnome-authentication-agent-1\n")
        self.assert_selection("multiple")

    def test_standalone_agents_prevent_another_start(self):
        for name in ("polkit-kde-authentication-agent-1", "polkit-mate-authentication-agent-1",
                     "polkit-gnome-authentication-agent-1", "lxqt-policykit-agent", "xfce-polkit",
                     "lxpolkit", "gnome-shell", "cinnamon", "polkit-dumb-agent (deleted)"):
            with self.subTest(name=name):
                self.processes.write_text(f"/usr/lib/{name}\n")
                self.assert_selection("other")

    def test_respects_custom_active_enabled_and_activating_services(self):
        self.units.write_text("custom-polkit.service loaded active running Local service\n")
        self.assert_selection("other")
        self.processes.write_text("/usr/lib/hyprpolkitagent/hyprpolkitagent\n")
        self.assert_selection("multiple")
        self.processes.write_text("")
        self.units.write_text("custom-polkit.service loaded activating start Local service\n")
        self.assert_selection("configured")
        self.units.write_text("")
        self.files.write_text("hyprpolkitagent.service disabled disabled\n"
                              "custom-policykit.service enabled-runtime disabled\n")
        self.assert_selection("configured")

    def test_respects_missing_masked_failed_or_transitioning_units(self):
        self.files.write_text("")
        self.assert_selection("missing")
        for state in ("masked", "masked-runtime"):
            self.files.write_text(f"hyprpolkitagent.service {state} disabled\n")
            self.assert_selection("masked")
        self.files.write_text("hyprpolkitagent.service disabled enabled\n")
        for load, status in (("not-found", "missing"), ("masked", "masked"), ("error", "unknown")):
            self.units.write_text(f"hyprpolkitagent.service {load} inactive dead Agent\n")
            self.assert_selection(status)
        for state in ("activating", "deactivating", "failed"):
            self.units.write_text(f"hyprpolkitagent.service loaded {state} start Agent\n")
            self.assert_selection("failed" if state == "failed" else "unknown")

    def test_incomplete_checks_never_trigger_a_start_or_leak_process_details(self):
        self.processes.write_text("/private/other-app\n")
        for file in (self.files, self.units, self.processes):
            content = file.read_text()
            file.unlink()
            self.assertNotIn("private", self.assert_selection("unknown").stderr)
            file.write_text(content)

    def test_rejects_unrecognized_operations(self):
        for args in ((), ("--start",), ("--status", "--ensure")):
            self.assertEqual(self.invoke(*args).returncode, 2)
        self.assertEqual(self.log.read_text(), "")


if __name__ == "__main__":
    unittest.main()
