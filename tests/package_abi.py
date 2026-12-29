"""Check direct ELF dependencies without running any packaged executable."""

from pathlib import Path
import re
import subprocess
import sys

# Arch packages without a versioned SONAME provision. Keep this list exact:
# even an ABI bump in an exception requires checking the provider again.
PACKAGE_ONLY = {
    "glibc": ("ld-linux-x86-64.so.2", "libc.so.6", "libm.so.6"),
    "gmp": ("libgmp.so.10",),
    "libcups": ("libcups.so.2",),
    "libdrm": ("libdrm.so.2",),
    "md4c": ("libmd4c.so.0",),
    "mesa": ("libgbm.so.1",),
    "qt6-base": ("libQt6Core.so.6", "libQt6DBus.so.6", "libQt6Gui.so.6",
                 "libQt6Network.so.6", "libQt6WaylandClient.so.6"),
    "qt6-declarative": ("libQt6Qml.so.6", "libQt6Quick.so.6", "libQt6QuickControls2.so.6"),
    "qt6-multimedia": ("libQt6Multimedia.so.6",),
    "qt6-webengine": ("libQt6WebEngineCore.so.6", "libQt6WebEngineQuick.so.6"),
    "syntax-highlighting": ("libKF6SyntaxHighlighting.so.6",),
    "taglib": ("libtag.so.2",),
    "tpm2-tss": ("libtss2-tcti-device.so.0",),
}
PROVIDERS = {lib: pkg for pkg, libs in PACKAGE_ONLY.items() for lib in libs}
INTERNAL = {"libhyprshelld-client.so", "libhyprshelld-ui.so"}
UI_APPLICATIONS = {
    "hyprshelld-" + name for name in ("settings", "calculatord", "calendard", "clock",
                                      "contacts", "email", "files", "notepadd", "weather")
}


def needed(path, member=None):
    with path.open("rb") as binary:
        header = binary.read(5)
    if header[:4] != b"\x7fELF":
        return set()
    bits = {1: 32, 2: 64}[header[4]]
    dynamic = subprocess.check_output(["readelf", "-dW", str(path)], text=True,
                                      env={"PATH": "/usr/bin", "LC_ALL": "C"})
    names = set(re.findall(r"\(NEEDED\).*?\[(.*?)\]", dynamic))
    executable = Path(member or path).name
    if executable in UI_APPLICATIONS and not INTERNAL <= names:
        raise ValueError(f"{executable} missing shared QML modules: {sorted(INTERNAL - names)}")
    return {(name, bits) for name in names}


def verify(libraries, depends, files, *, expanded):
    packages = {re.split("[<>=]", dep)[0] for dep in depends}
    missing = []
    if not libraries:
        raise ValueError("No dynamic dependencies found")
    for name, bits in sorted(libraries):
        if name in INTERNAL:
            if not any(Path(path).name == name for path in files):
                missing.append(f"{name} (internal)")
        elif name in ("libical.so.4.0", "libical-glib.so.4.0"):
            # A minor update can remove these files. Require the range both
            # before packaging and in the split package's final metadata.
            for bound in ("libical>=4.0", "libical<4.1"):
                if bound not in depends:
                    missing.append(f"{name} ({bound})")
        elif name in PROVIDERS:
            if PROVIDERS[name] not in packages:
                missing.append(f"{name} ({PROVIDERS[name]})")
        else:
            match = re.fullmatch(r"(lib.+\.so)\.([0-9.]+)", name)
            if not match:
                missing.append(name)
                continue
            library, version = match.groups()
            expected = f"{library}={version}-{bits}" if expanded else library
            if expected not in depends:
                missing.append(expected)
    if missing:
        raise ValueError("Missing ELF dependencies: " + ", ".join(missing))


if __name__ == "__main__":
    files = [p for p in Path(sys.argv[1]).rglob("*") if not p.is_symlink() and p.is_file()]
    libraries = set().union(*(needed(path) for path in files))
    verify(libraries, set(sys.argv[2:]), files, expanded=False)
