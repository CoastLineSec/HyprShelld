#!/usr/bin/env python3
import os
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import time
import unittest


TEMPLATE = Path(sys.argv.pop(1)).read_text()
VERIFY = Path(sys.argv.pop(1)).read_text()
CLEANUP = Path(sys.argv.pop(1)).read_text()
PACKAGED_START = Path(sys.argv.pop(1)).read_text()


class SessionStartTest(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory(prefix="hsd-session-")
        self.addCleanup(directory.cleanup)
        self.runtime = Path(directory.name)
        self.display = "wayland-4"
        self.signature = "current_1_0"
        self.instance = self.runtime / "hypr" / self.signature
        self.instance.mkdir(parents=True)
        self.open_socket(self.runtime / self.display)
        self.open_socket(self.instance / ".socket.sock")
        self.lock = self.instance / "hyprland.lock"
        self.lock.write_text(f"{os.getpid()}\n{self.display}\n")

        self.environment = {
            "XDG_RUNTIME_DIR": str(self.runtime),
            "WAYLAND_DISPLAY": self.display,
            "HYPRLAND_INSTANCE_SIGNATURE": self.signature,
        }
        self.mock_systemctl = self.write_executable("systemctl", """#!/usr/bin/bash
set -euo pipefail
cd "$XDG_RUNTIME_DIR"
case "$*" in
    '--user is-active --quiet graphical-session.target') test -f active ;;
    '--user show -p ActiveState --value graphical-session.target')
        if [[ -e active ]]; then printf 'active\\n'; else printf 'inactive\\n'; fi ;;
    '--user show-environment') cat manager-environment ;;
    '--user --job-mode=fail start hyprshelld.target') printf '%s\n' "$*" >> start ;;
    '--user --job-mode=fail start hyprshelld-legacy-session@'*.service) printf '%s\n' "$*" >> legacy-start ;;
    '--user --job-mode=replace stop hyprshelld.target') printf '%s\n' "$*" >> stop ;;
    *) exit 2 ;;
esac
""")
        self.mock_hyprctl = self.write_executable("hyprctl", """#!/usr/bin/bash
set -euo pipefail
if [[ $# == 3 && $1 == -i && $2 == "$HYPRLAND_INSTANCE_SIGNATURE" && $3 == version ]]; then
    exec cat "$XDG_RUNTIME_DIR/version"
fi
[[ $# == 4 && $1 == -i && $2 == "$HYPRLAND_INSTANCE_SIGNATURE" && $3 == -j && $4 == monitors ]]
test -f "$XDG_RUNTIME_DIR/reachable"
""")
        self.verify = self.write_executable("verify", VERIFY.replace(
            "@HYPRSHELLD_SESSION_SYSTEMCTL@", str(self.mock_systemctl)
        ).replace("@HYPRCTL_EXECUTABLE@", str(self.mock_hyprctl)))
        self.starter = self.write_executable("starter", TEMPLATE.replace(
            "@HYPRSHELLD_SESSION_SYSTEMCTL@", str(self.mock_systemctl)
        ).replace("@CMAKE_INSTALL_FULL_LIBEXECDIR@/hyprshelld/hyprshelld-session-verify", str(self.verify)))
        self.cleanup = self.write_executable("cleanup", CLEANUP.replace(
            "/usr/bin/systemctl", str(self.mock_systemctl)
        ))
        self.login = self.write_executable("login", """#!/usr/bin/bash
case "$*" in
    '--publish-context') exit 0 ;;
    '--validate-legacy-instance '*) test -e "$XDG_RUNTIME_DIR/packaged" ;;
    *) exit 2 ;;
esac
""")
        self.packaged_start = self.write_executable("packaged-start", PACKAGED_START.replace(
            "/usr/bin/systemctl", str(self.mock_systemctl)
        ).replace("/usr/bin/hyprctl", str(self.mock_hyprctl)).replace(
            "/usr/lib/hyprshelld/login-desktop-session", str(self.login)
        ).replace("/usr/bin/hyprshelld-session-start", "/usr/bin/true"))

    def open_socket(self, path):
        stream = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.addCleanup(stream.close)
        stream.bind(str(path))
        stream.listen()
        return stream

    def write_executable(self, name, source):
        path = self.runtime / name
        path.write_text(source)
        path.chmod(0o700)
        return path

    def show_environment(self, signature, desktops="Hyprland"):
        desktop_line = "" if desktops is None else f"XDG_CURRENT_DESKTOP={desktops}\n"
        (self.runtime / "manager-environment").write_text(
            f"WAYLAND_DISPLAY={self.display}\nHYPRLAND_INSTANCE_SIGNATURE={signature}\n"
            f"{desktop_line}"
        )

    def set_ready(self):
        (self.runtime / "active").touch()
        self.show_environment(self.signature)
        (self.runtime / "reachable").touch()

    def run_starter(self, *arguments):
        return subprocess.run(
            [self.starter, *arguments], env=self.environment, capture_output=True,
            text=True, timeout=10
        )

    def test_verified_session_starts_only_the_shell_target(self):
        self.set_ready()
        result = self.run_starter()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual((self.runtime / "start").read_text(),
                         "--user --job-mode=fail start hyprshelld.target\n")

    def test_portal_routing_checks_manager_desktop_list_without_changing_it(self):
        self.set_ready()
        self.environment["XDG_CURRENT_DESKTOP"] = "Hyprland"
        manager = self.runtime / "manager-environment"
        for desktop in (None, "", "Other", "Other:HyprlandTest"):
            with self.subTest(desktop=desktop):
                self.show_environment(self.signature, desktop)
                original = manager.read_text() + "PRIVATE_VALUE=Hyprland\n"
                manager.write_text(original)
                result = self.run_starter()
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertIn("XDG_CURRENT_DESKTOP", result.stderr)
                self.assertIn("Screen sharing and capture", result.stderr)
                self.assertNotIn("PRIVATE_VALUE", result.stderr)
                self.assertEqual(manager.read_text(), original)
        self.assertEqual(len((self.runtime / "start").read_text().splitlines()), 4)

    def test_portal_routing_accepts_hyprland_among_other_desktops(self):
        self.set_ready()
        self.environment["XDG_CURRENT_DESKTOP"] = "Other"
        for desktop in ("Hyprland", "hyprland:Other", "Other:HYPRLAND:Another"):
            with self.subTest(desktop=desktop):
                self.show_environment(self.signature, desktop)
                result = self.run_starter()
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertEqual(result.stderr, "")

    def test_waits_for_active_session_and_new_environment(self):
        self.show_environment("old_2_0")
        with subprocess.Popen([self.starter], env=self.environment) as process:
            time.sleep(0.2)
            self.assertFalse((self.runtime / "start").exists())
            (self.runtime / "active").touch()
            (self.runtime / "reachable").touch()
            time.sleep(0.2)
            self.assertFalse((self.runtime / "start").exists())
            self.show_environment(self.signature)
            self.assertEqual(process.wait(timeout=8), 0)
        self.assertTrue((self.runtime / "start").exists())

    def test_rejects_wrong_compositor_display(self):
        self.set_ready()
        self.lock.write_text(f"{os.getpid()}\nwayland-3\n")
        result = self.run_starter()
        self.assertEqual(result.returncode, 1)
        self.assertIn("could not verify", result.stderr)
        self.assertFalse((self.runtime / "start").exists())

    def test_rejects_missing_hyprland_context(self):
        del self.environment["HYPRLAND_INSTANCE_SIGNATURE"]
        result = self.run_starter()
        self.assertEqual(result.returncode, 1)
        self.assertIn("from a Hyprland session", result.stderr)
        self.assertFalse((self.runtime / "start").exists())

    def test_direct_systemd_guard_checks_readiness_without_requesting_a_start(self):
        self.set_ready()
        subprocess.run([self.verify], env=self.environment, check=True, timeout=10)
        self.assertFalse((self.runtime / "start").exists())
        del self.environment["HYPRLAND_INSTANCE_SIGNATURE"]
        self.assertNotEqual(subprocess.run([self.verify], env=self.environment, timeout=10).returncode, 0)
        self.assertFalse((self.runtime / "start").exists())

    def test_cleanup_stops_only_its_shell_instance(self):
        self.set_ready()
        stopped = self.runtime / "stop"
        subprocess.run([self.cleanup, "old_2_0"], env=self.environment, check=True)
        self.assertFalse(stopped.exists())
        subprocess.run([self.cleanup, self.signature], env=self.environment, check=True)
        self.assertEqual(stopped.read_text(), "--user --job-mode=replace stop hyprshelld.target\n")

    def test_packaged_legacy_session_uses_only_its_own_anchor(self):
        self.show_environment(self.signature)
        (self.runtime / "packaged").touch()
        (self.runtime / "version").write_text("Hyprland 0.56.2 built from branch fixture\n")
        subprocess.run([self.packaged_start], env=self.environment, check=True, timeout=10)
        self.assertEqual((self.runtime / "legacy-start").read_text(),
                         f"--user --job-mode=fail start hyprshelld-legacy-session@{self.signature}.service\n")

    def test_packaged_launch_reuses_active_target_and_rejects_other_versions(self):
        self.set_ready()
        (self.runtime / "packaged").touch()
        version = self.runtime / "version"
        version.write_text("Hyprland 0.56.2 built from branch fixture\n")
        subprocess.run([self.packaged_start], env=self.environment, check=True, timeout=10)
        self.assertFalse((self.runtime / "legacy-start").exists())
        (self.runtime / "active").unlink()
        version.write_text("Hyprland 0.57.2 built from branch fixture\n")
        subprocess.run([self.packaged_start], env=self.environment, check=True, timeout=10)
        self.assertFalse((self.runtime / "legacy-start").exists())

    def test_public_starter_and_unqualified_packaged_session_cannot_create_anchor(self):
        self.show_environment(self.signature)
        (self.runtime / "version").write_text("Hyprland 0.56.2 built from branch fixture\n")
        subprocess.run([self.packaged_start], env=self.environment, check=True, timeout=10)
        self.assertFalse((self.runtime / "legacy-start").exists())
        (self.runtime / "packaged").touch()
        result = self.run_starter()
        self.assertNotEqual(result.returncode, 0)
        self.assertFalse((self.runtime / "legacy-start").exists())

    def test_legacy_cleanup_accepts_removed_environment_but_preserves_other_owner(self):
        self.show_environment("replacement_3_4")
        stopped = self.runtime / "stop"
        environment = dict(self.environment, EXIT_CODE="exited", EXIT_STATUS="0")
        subprocess.run([self.cleanup, self.signature, "--legacy-instance"], env=environment, check=True)
        self.assertFalse(stopped.exists())
        (self.runtime / "manager-environment").write_text("")
        subprocess.run([self.cleanup, self.signature, "--legacy-instance"], env=environment, check=True)
        self.assertEqual(stopped.read_text(), "--user --job-mode=replace stop hyprshelld.target\n")

    def test_failed_legacy_watcher_does_not_stop_matching_shell(self):
        self.show_environment(self.signature)
        for code, status in (("exited", "1"), ("killed", "TERM")):
            with self.subTest(code=code, status=status):
                environment = dict(self.environment, EXIT_CODE=code, EXIT_STATUS=status)
                subprocess.run([self.cleanup, self.signature, "--legacy-instance"], env=environment, check=True)
                self.assertFalse((self.runtime / "stop").exists())


if __name__ == "__main__":
    unittest.main()
