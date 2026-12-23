"""The packaged Markdown manual must work without a source/build checkout."""
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest
from urllib.parse import unquote, urlsplit


ROOT = Path(__file__).resolve().parents[1]


def run(*args, **kwargs):
    result = subprocess.run(*args, **kwargs, capture_output=True, text=True, timeout=30)
    if result.returncode:
        raise AssertionError(f"Command failed: {result.args}\n{result.stdout}\n{result.stderr}")
    return result


def prose(page):
    # Current manual syntax: inline Markdown links/images and HTML href/src.
    # Ignore literal examples so commands and sample markup are not hyperlinks.
    return re.sub(r"^```[^\n]*\n.*?^```\s*$", "", page.read_text(),
                  flags=re.MULTILINE | re.DOTALL)


def links_in(page):
    text = prose(page)
    return re.findall(r"\]\(([^()\s]+)\)", text) + re.findall(
        r'''(?:href|src|srcset)=["']([^"']+)["']''', text)


def anchors_in(page):
    # GitHub-style fragments for the manual's ATX headings and explicit aliases.
    text = prose(page)
    anchors = set(re.findall(r"""<a (?:id|name)=["']([^"']+)["']""", text))
    for title in re.findall(r"^#{1,6} +(.+)$", text, re.MULTILINE):
        slug = re.sub(r"[^\w -]", "", title.strip().lower()).replace(" ", "-")
        anchors.add(slug)
    return anchors


def check_local_links(root):
    errors = []
    count = 0
    anchors = {}
    for page in root.rglob("*.md"):
        for link in links_in(page):
            parsed = urlsplit(link)
            if parsed.scheme:
                if parsed.scheme not in ("http", "https", "mailto"):
                    errors.append(f"{page}: nonportable URL {link}")
                continue
            target = (page.parent / unquote(parsed.path)).resolve() if parsed.path else page
            if not target.is_relative_to(root) or not target.exists():
                errors.append(f"{page.relative_to(root)}: missing/outside manual {link}")
            elif target.suffix == ".md" and parsed.fragment:
                if target not in anchors:
                    anchors[target] = anchors_in(target)
                if unquote(parsed.fragment) not in anchors[target]:
                    errors.append(f"{page.relative_to(root)}: missing section {link}")
            count += 1
    return count, errors


class ManualInstall(unittest.TestCase):
    def test_guide_reaches_every_topic(self):
        manual = ROOT / "docs"
        pending = [manual / "index.md"]
        reached = set()
        while pending:
            page = pending.pop()
            if page in reached:
                continue
            reached.add(page)
            for link in links_in(page):
                url = urlsplit(link)
                if url.scheme or not url.path.endswith(".md"):
                    continue
                target = (page.parent / unquote(url.path)).resolve()
                if target.is_relative_to(manual):
                    pending.append(target)
        # Old contributor links remain valid without taking up space in the user guide.
        redirects = ROOT / "tools/reference"
        for page in manual.rglob("*.md"):
            if page.parent == manual and (redirects / page.name).is_file():
                self.assertIn(f"](../tools/reference/{page.name})", page.read_text())
                continue
            self.assertIn(page, reached, f"Unlinked guide: {page.relative_to(manual)}")

    def test_installed_and_relocated_manual(self):
        with tempfile.TemporaryDirectory(prefix="hyprshelld-manual-") as directory:
            scratch = Path(directory)
            project = scratch / "project"
            project.mkdir()
            # Configure only the real documentation install rules: no runtime
            # compilation, installed processes, session bus, or desktop access.
            (project / "CMakeLists.txt").write_text(
                'cmake_minimum_required(VERSION 3.24)\n'
                'project(ManualInstall NONE)\n'
                f'set(PROJECT_SOURCE_DIR "{ROOT}")\n'
                'set(CMAKE_INSTALL_DATADIR "share")\n'
                f'include("{ROOT}/tools/install_manual.cmake")\n')
            build = scratch / "build"
            stage = scratch / "stage"
            run(["cmake", "-S", str(project), "-B", str(build),
                 "-DCMAKE_INSTALL_PREFIX=/opt/manual-test"])
            run(["cmake", "--install", str(build), "--component", "Documentation"],
                env={**os.environ, "DESTDIR": str(stage)})
            installed = stage / "opt/manual-test/share/doc/hyprshelld"
            self.assertTrue((installed / "docs/index.md").is_file())
            self.assertFalse((installed / "guide").exists())
            self.assertFalse(list(installed.rglob("keyboard-shortcuts-reference-v1.json")))
            self.assertFalse(list(installed.rglob("legacy-keybindings.lua")))
            self.assertFalse(any(path.is_symlink() for path in installed.rglob("*")))
            count, errors = check_local_links(installed)
            self.assertGreater(count, 750)
            self.assertEqual(errors, [])
            # Every topic and asset survives installation, not only the index.
            for source in (ROOT / "docs").rglob("*"):
                if source.is_file():
                    target = installed / source.relative_to(ROOT)
                    self.assertTrue(target.is_file(), source)
                    self.assertEqual(source.read_bytes(), target.read_bytes(), source)
            for relative in ("README.md", "data/branding/hyprshelld-logo.png",
                             "data/timezones/README.md", "data/timezones/land.bin",
                             "tools/build-time-zone-index.py",
                             "data/branding/OFL-Manrope.txt",
                             "data/wallpaper/backgrounds/quiet-peaks-light.png",
                             "data/wallpaper/backgrounds/quiet-peaks-dark.png",
                             "packaging/arch/PKGBUILD.in",
                             "packaging/native/hyprlogin.LICENSE",
                             "docs/lock-login.md"):
                self.assertEqual(hashlib.sha256((ROOT / relative).read_bytes()).digest(),
                                 hashlib.sha256((installed / relative).read_bytes()).digest())
            # Exact referenced files are available even before publication.
            # Every installed document, image, or code reference is unchanged.
            technical = "tools/reference/searchd-integration.md"
            self.assertIn("](../../src/searchd/", (ROOT / technical).read_text())
            self.assertEqual((ROOT / technical).read_bytes(), (installed / technical).read_bytes())
            for target in installed.rglob("*"):
                if target.is_file():
                    self.assertEqual((ROOT / target.relative_to(installed)).read_bytes(),
                                     target.read_bytes(), target)
            self.assertIn("not a complete buildable", (installed / "docs/installation.md").read_text())
            relocated = scratch / "offline manual with spaces"
            shutil.copytree(installed, relocated)
            shutil.rmtree(build)
            shutil.rmtree(stage)
            self.assertEqual(check_local_links(relocated), (count, []))
            # A missing image and an escaped local link must actually fail this
            # check, so passing cannot depend on the surrounding source tree.
            (relocated / "data/branding/hyprshelld-logo.png").unlink()
            self.assertTrue(check_local_links(relocated)[1])
            (relocated / "broken.md").write_text("[missing](docs/index.md#no-such-section)\n")
            self.assertTrue(any("missing section" in error for error in check_local_links(relocated)[1]))
            (relocated / "broken.md").write_text("[outside](../project/CMakeLists.txt)\n")
            self.assertTrue(any("outside" in error for error in check_local_links(relocated)[1]))

    def test_package_uses_one_documentation_installer(self):
        recipe = (ROOT / "packaging/arch/PKGBUILD.in").read_text()
        self.assertIn('DESTDIR="$pkgdir" cmake --install', recipe)
        self.assertNotIn("/guide", recipe)
        self.assertNotIn('cp -a "$srcdir/hyprshelld-source/docs"', recipe)
        self.assertIn("include(tools/install_manual.cmake)", (ROOT / "CMakeLists.txt").read_text())


if __name__ == "__main__":
    unittest.main()
