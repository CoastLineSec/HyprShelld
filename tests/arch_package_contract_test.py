"""Local package inputs must match the working tree and preserve ownership."""
import hashlib
from pathlib import Path
import subprocess
import tarfile
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]


class ArchPackageContract(unittest.TestCase):
    def test_snapshot_and_recipe(self):
        with tempfile.TemporaryDirectory(prefix="hyprshelld-package-contract-") as directory:
            stage = Path(directory)
            command = ["bash", str(ROOT / "tools/prepare-arch-package.sh"), str(stage)]
            subprocess.run(command, check=True, capture_output=True, text=True)
            archive = stage / "hyprshelld-source.tar.gz"
            digest = hashlib.sha256(archive.read_bytes()).hexdigest()
            recipe = (stage / "PKGBUILD").read_text()
            self.assertIn(f"pkgver=0.0.0.dev.{digest[:16]}", recipe)
            self.assertIn(f"sha256sums=('{digest}')", recipe)
            self.assertNotIn("@SHA256@", recipe)
            self.assertNotIn("SKIP", recipe)
            subprocess.run(["bash", "-n", str(stage / "PKGBUILD")], check=True)
            with tarfile.open(archive) as contents:
                names = contents.getnames()
                for name in names:
                    parts = Path(name).parts
                    self.assertEqual(parts[0], "hyprshelld-source")
                    self.assertNotIn("..", parts)
                    self.assertNotIn(".git", parts)
                    self.assertNotIn("build", parts)
                    self.assertNotIn("__pycache__", parts)
                for name in ("src/settings/Main.qml", "src/searchd/main.cpp", "CMakeLists.txt"):
                    self.assertEqual(
                        contents.extractfile(f"hyprshelld-source/{name}").read(),
                        (ROOT / name).read_bytes(),
                    )
            # A mistaken retry must not overwrite already staged/package files.
            result = subprocess.run(command, capture_output=True, text=True)
            self.assertNotEqual(result.returncode, 0)
            self.assertEqual(hashlib.sha256(archive.read_bytes()).hexdigest(), digest)

    def test_dependencies_and_no_live_hooks(self):
        recipe = (ROOT / "packaging/arch/PKGBUILD.in").read_text()
        for dependency in ("hyprland=0.56.2", "hyprland-guiutils>=0.2.2", "hyprsunset=0.4.0", "quickshell=0.3.1",
                           "procps-ng", "hyprpaper>=0.8.4", "hyprwire>=0.3.1", "hyprpicker>=0.4.7", "poppler>=26.08", "exiv2>=0.28", "taglib>=2.0",
                           "attr>=2.5", "glib2>=2.80", "qt6-wayland", "qt6-shadertools>=6.8", "python-jsonschema"):
            self.assertIn(f"'{dependency}'", recipe)
        self.assertIn("optdepends=('geoclue:", recipe)
        # CMake converts an untyped relative -D value to a build-host absolute
        # path when it first encounters this CACHE PATH option.
        self.assertIn("-DHYPRSHELLD_SYSTEMD_USER_UNIT_DIR=/usr/lib/systemd/user", recipe)
        self.assertIn('DESTDIR="$pkgdir" cmake --install', recipe)
        self.assertNotIn("systemctl ", recipe)
        self.assertNotIn("hyprctl ", recipe)
        self.assertNotIn("install=", recipe)

    def test_permission_prompt_dependency_is_required_without_running_it(self):
        configuration = (ROOT / "CMakeLists.txt").read_text()
        self.assertIn(
            "find_program(HYPRLAND_DIALOG_EXECUTABLE NAMES hyprland-dialog REQUIRED)",
            configuration,
        )
        # Discovering the helper must not open a permission prompt while building.
        self.assertNotIn("COMMAND ${HYPRLAND_DIALOG_EXECUTABLE}", configuration)


if __name__ == "__main__":
    unittest.main()
