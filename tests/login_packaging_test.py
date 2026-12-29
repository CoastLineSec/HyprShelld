#!/usr/bin/env python3
"""Offline qualification of separately staged base/login components.

Nothing is installed, started, enabled, or executed from either stage. The only
systemd operation is analyze/verify in a temporary root with inert dependency
units and executable placeholders. Optional ALPM archives are inspected only.
"""

import argparse
import os
from pathlib import Path, PurePosixPath
import re
import subprocess
import tempfile


def check(condition, detail):
    if not condition:
        raise AssertionError(detail)


def inventory(root):
    check(root.is_dir(), f"missing stage: {root}")
    return {p.relative_to(root).as_posix(): p for p in root.rglob("*") if p.is_file() or p.is_symlink()}


def inspect_archive(archive, stage):
    def tar(*arguments):
        return subprocess.check_output(["bsdtar", *arguments, str(archive)], env={"PATH": "/usr/bin", "LC_ALL": "C"})

    members = tar("-tf").decode().splitlines()
    files = set()
    for name in members:
        check(not name.startswith("/") and ".." not in PurePosixPath(name).parts, f"unsafe archive member {name}")
        if not name.endswith("/") and not name.startswith("."):
            check(name.startswith("usr/"), f"unexpected package-owned path {name}")
            files.add(name)
    check(files == set(stage), f"archive/stage manifest mismatch: {archive.name}: {files ^ set(stage)}")
    for row in tar("--numeric-owner", "-tvf").decode().splitlines():
        fields = row.split()
        check(fields[2:4] == ["0", "0"], f"non-root archive owner: {row}")
        check(row[0] in "-dl", f"unexpected special archive member: {row}")
    metadata = subprocess.check_output(["bsdtar", "-xOf", str(archive), ".PKGINFO"], text=True)
    depends = {line.removeprefix("depend = ") for line in metadata.splitlines() if line.startswith("depend = ")}
    # Verify makepkg actually expanded each declaration for the corresponding
    # split package. No packaged binary is executed during inspection.
    required = set()
    for path in stage.values():
        if path.is_symlink() or not os.access(path, os.X_OK):
            continue
        with path.open("rb") as binary:
            header = binary.read(5)
        if header[:4] != b"\x7fELF":
            continue
        bits = {1: 32, 2: 64}[header[4]]
        dynamic = subprocess.check_output(["readelf", "-d", str(path)], text=True, env={"PATH": "/usr/bin", "LC_ALL": "C"})
        for name, version in re.findall(r"\(NEEDED\).*?\[(lib(?:hypr[a-z]+|sdbus-c\+\+)\.so)\.([0-9.]+)\]", dynamic):
            required.add(f"{name}={version}-{bits}")
    check(required and required <= depends, f"{archive.name} missing ABI dependencies: {sorted(required - depends)}")
    print(f"PASS archive manifest/ownership: {archive.name} ({len(files)} files, {len(required)} ABI dependencies)")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--base-stage", type=Path, required=True)
    parser.add_argument("--login-stage", type=Path, required=True)
    parser.add_argument("--base-archive", type=Path)
    parser.add_argument("--login-archive", type=Path)
    args = parser.parse_args()
    base, login = inventory(args.base_stage), inventory(args.login_stage)
    check(not (base.keys() & login.keys()), f"package path collisions: {base.keys() & login.keys()}")
    check(not any(p.startswith("etc/") for p in login), "login package owns mutable /etc configuration")
    # The base package also ships the three system networking helpers.
    network_units = {
        "usr/lib/systemd/system/hyprshelld-incoming-firewall.service",
        "usr/lib/systemd/system/hyprshelld-network-sharing@.service",
        "usr/lib/systemd/system/hyprshelld-nm-preview@.service",
    }
    unexpected = {p for p in base if p.startswith("usr/lib/systemd/system/")} - network_units
    check(not unexpected, f"unexpected system units in the base stage: {sorted(unexpected)}")
    check(not any(p.startswith("usr/share/hyprshelld/login/") for p in base), "base stage includes optional login runtime data")
    expected_executables = {
        "hyprshelld-hyprlogin", "hyprshelld-login-image", "hyprshelld-login-prepare",
        "hyprshelld-login-status", "hyprshelld-login-system-helper", "login-desktop-cleanup",
        "login-desktop-prepare", "login-desktop-session", "login-greeter-session",
        "login-prepare-vt", "login-run-greeter", "login-start-shell",
    }
    executables = {name for name, path in login.items() if os.access(path, os.X_OK)}
    check(executables == {"usr/lib/hyprshelld/" + name for name in expected_executables}, "unexpected optional executable ownership")
    check(not (executables & base.keys()), "base owns optional executables")
    for name in executables:
        path = login[name]
        check(not path.is_symlink() and not (path.stat().st_mode & 0o6022), f"unsafe executable mode: {name}")
        if path.read_bytes().startswith(b"#!"):
            subprocess.run(["bash", "-n", str(path)], check=True)
    for name in ("hyprshelld-lock-clock", "hyprshelld-lock-control"):
        check("usr/lib/hyprshelld/" + name in base, f"missing shared base helper {name}")
    check("usr/bin/hyprshelld-wallpaper-image" in base, "missing shared image worker")
    session_start = base.get("usr/bin/hyprshelld-session-start")
    check(session_start is not None and os.access(session_start, os.X_OK), "missing session starter")
    subprocess.run(["bash", "-n", str(session_start)], check=True)
    check(login["usr/lib/hyprshelld/login-start-shell"].read_text().splitlines()[-1] ==
          "exec /usr/bin/hyprshelld-session-start", "login shell bootstrap bypasses the base session starter")
    starter = login["usr/share/hyprshelld/login/desktop.lua"].read_text()
    check('hl.monitor({output = "", mode = "preferred", position = "auto"' in starter and
          'hl.bind("SUPER + space", hl.dsp.global("hyprshelld:launcher")' in starter,
          "missing automatic display setup or launcher shortcut in the starter configuration")
    legacy_session = login["usr/lib/systemd/user/hyprshelld-legacy-session@.service"].read_text()
    check("\nBindsTo=graphical-session.target\n" in legacy_session and "\n[Install]" not in legacy_session,
          "legacy session lease does not belong to the optional login companion")
    check("--hold-legacy-instance %i\n" in legacy_session and
          "login-desktop-cleanup %i --legacy-instance\n" in legacy_session,
          "legacy session lease is not tied to the compositor instance")
    native = login["usr/lib/hyprshelld/hyprshelld-hyprlogin"].read_bytes()
    check(b"/usr/lib/hyprshelld/login-desktop-session" in native, "native startup-helper prefix mismatch")
    check(b"/usr/lib/hyprshelld/hyprshelld-lock-control" in native, "native controls-helper prefix mismatch")
    print(f"PASS disjoint stages and fixed executable prefixes ({len(base)} base / {len(login)} login files)")

    def text(name):
        return login[name].read_text()

    check("Copyright" in text("usr/share/licenses/hyprshelld-login/hyprlogin.LICENSE"), "upstream notice absent")
    check('user = "hyprshelld-greeter"' in text("usr/share/hyprshelld/login/greetd.toml"), "greeter account mismatch")
    check('source_profile = false' in text("usr/share/hyprshelld/login/greetd.toml"), "greeter sources user profiles")
    check("/usr/bin/nologin" in text("usr/lib/sysusers.d/hyprshelld-login.conf"), "greeter account has a login shell")
    check("/run/hyprshelld-login 0700 hyprshelld-greeter hyprshelld-greeter" in text("usr/lib/tmpfiles.d/hyprshelld-login.conf"), "greeter runtime permissions mismatch")
    hook = text("usr/share/libalpm/hooks/hyprshelld-login-remove.hook")
    for required in ("Operation = Remove", "Target = hyprshelld-login", "When = PreTransaction", "AbortOnFail",
                     "Exec = /usr/lib/hyprshelld/hyprshelld-login-system-helper --prepare-removal"):
        check(required in hook, f"removal hook missing {required}")
    check("Operation = Install" not in hook and "Operation = Upgrade" not in hook, "install/upgrade hook unexpectedly mutates login")
    activation = text("usr/share/dbus-1/system-services/org.hyprshelld.Login1.service")
    check("Exec=/usr/lib/hyprshelld/hyprshelld-login-system-helper" in activation and "User=root" in activation, "D-Bus activation prefix/identity mismatch")
    helper_unit = text("usr/lib/systemd/system/hyprshelld-login-system.service")
    for required in ("AmbientCapabilities=CAP_SETUID", "NoNewPrivileges=yes",
                     "ProtectHome=yes", "ProtectSystem=strict", "MemoryMax=512M"):
        check(f"\n{required}\n" in helper_unit, f"image privilege-drop contract missing {required}")
    print("PASS account, permissions, notice, explicit activation and scoped removal-hook contracts")

    if args.base_archive:
        inspect_archive(args.base_archive, base)
    if args.login_archive:
        inspect_archive(args.login_archive, login)

    with tempfile.TemporaryDirectory(prefix="hsd-login-package-") as temporary:
        root = Path(temporary)
        def fixture_file(relative, data, executable=False):
            target = root / relative
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_text(data)
            target.chmod(0o755 if executable else 0o644)

        unit_directory = "usr/lib/systemd/system/"
        unit_names = []
        for name, source in login.items():
            if not name.startswith(unit_directory):
                continue
            unit_names.append(PurePosixPath(name).name)
            contents = source.read_text()
            fixture_file(name, contents)
            for command in re.findall(r"^Exec\w*=([^\n]+)", contents, re.MULTILINE):
                program = command.split()[0].lstrip("-+!:@")
                check(program in ("/usr/bin/greetd", "/usr/bin/setpriv") or program.lstrip("/") in base or program.lstrip("/") in login,
                      f"unit executable is absent from packages/dependencies: {program}")
                fixture_file(program.lstrip("/"), "#!/bin/sh\nexit 0\n", True)
        fixture_file("usr/bin/true", "#!/bin/sh\nexit 0\n", True)
        for name in ("sysinit.target", "basic.target", "sockets.target", "shutdown.target", "multi-user.target", "graphical.target"):
            fixture_file(unit_directory + name, "[Unit]\nDescription=Inert validation fixture\nDefaultDependencies=no\n")
        for name in ("systemd-user-sessions.service", "getty@.service", "dbus.service"):
            fixture_file(unit_directory + name, "[Unit]\nDescription=Inert validation fixture\nDefaultDependencies=no\n[Service]\nType=oneshot\nExecStart=/usr/bin/true\nRemainAfterExit=yes\n")
        fixture_file(unit_directory + "dbus.socket", "[Socket]\nListenStream=/run/dbus/system_bus_socket\n")
        fixture_file("etc/os-release", "ID=hyprshelld-validation-fixture\n")
        environment = {"PATH": "/usr/bin", "LC_ALL": "C", "SYSTEMD_LOG_LEVEL": "warning", "SYSTEMD_COLORS": "0",
                       "DBUS_SYSTEM_BUS_ADDRESS": "unix:path=" + str(root / "absent-bus"),
                       "DBUS_SESSION_BUS_ADDRESS": "unix:path=" + str(root / "absent-bus")}
        result = subprocess.run(["systemd-analyze", "--root=" + temporary, "--man=no", "--generators=no", "verify", *unit_names],
                                text=True, capture_output=True, env=environment, timeout=30)
        check(result.returncode == 0, "staged systemd syntax failed:\n" + result.stdout + result.stderr)
        check(not result.stderr.strip(), "staged systemd warnings:\n" + result.stderr)
        print("PASS staged systemd-analyze verify (temporary root; generators disabled; inert placeholders only)")


if __name__ == "__main__":
    main()
