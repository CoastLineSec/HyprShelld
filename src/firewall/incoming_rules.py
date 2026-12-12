"""Trusted desktop entries, socket inventory and per-zone packet classification."""

import configparser
import hashlib
import ipaddress
import json
import os
import re
import shlex
import stat
import subprocess
from functools import lru_cache
from pathlib import Path

ZONES = ("hyprshelld", "home", "work", "public")
TABLE = "hyprshelld_incoming"
ID = re.compile(r"[a-zA-Z0-9][a-zA-Z0-9._+-]{0,180}\.desktop\Z")
UNIT = re.compile(r"hyprshelld-app-[0-9]+-[0-9a-f]{24}\.service\Z")
IFACE = re.compile(r"[a-zA-Z0-9_.:-]{1,15}\Z")
FAMILIES = {4: "inet", 6: "inet6"}


def command(argv, *, data=None, timeout=8):
    try:
        p = subprocess.run(
            argv,
            input=data,
            text=True,
            capture_output=True,
            check=False,
            timeout=timeout,
            env={"PATH": "/usr/bin", "LANG": "C", "SYSTEMD_PAGER": "cat"},
        )
    except (OSError, subprocess.TimeoutExpired):
        # An invocation can contain an activation token. Never include its
        # arguments in a D-Bus error or journal traceback.
        raise RuntimeError(f"{Path(argv[0]).name} was unavailable or timed out.") from None
    if p.returncode:
        raise RuntimeError(f"{Path(argv[0]).name} did not complete the request.")
    return p.stdout


def trusted(path):
    original = Path(path)
    resolved = original.resolve(strict=True)
    # A root-owned target is insufficient when a user can retarget an alias
    # or replace a component of its lookup path.
    for node in {original, *original.parents, resolved, *resolved.parents}:
        info = node.lstat()
        writable = not stat.S_ISLNK(info.st_mode) and info.st_mode & 0o022
        if info.st_uid != 0 or writable:
            raise ValueError("Application files must be installed by the system administrator.")
    if not resolved.is_file():
        raise ValueError("No system application file.")
    return resolved


@lru_cache(maxsize=256)
def executable_digest(path, revision):
    # The changing stat tuple is only a cache key. The saved identity remains
    # stable across mounts, reboots and an identical reinstall.
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


SHARED_LAUNCHER = re.compile(
    r"(?:env|.*sh|python[\d.]*|node(?:js)?|electron[\d.-]*|java|perl|ruby|"
    r"flatpak|snap|wine(?:64)?|busybox|toolbox|distrobox|systemd-run|gio|gtk-launch|"
    r"xdg-open|xdg-terminal-exec|x-terminal-emulator|(?:gnome|xfce4|mate)-terminal|"
    r"xterm|urxvt|konsole|kgx|kitty|foot(?:client)?|alacritty|terminator|wezterm(?:-gui)?)"
)


def desktop(app):
    if not ID.fullmatch(app):
        raise ValueError("Invalid desktop application.")
    file = trusted(Path("/usr/share/applications") / app)
    cfg = configparser.ConfigParser(interpolation=None, strict=True)
    cfg.read_string(file.read_text(encoding="utf-8"))
    entry = cfg["Desktop Entry"]
    if (
        entry.get("Type") != "Application"
        or any(
            entry.getboolean(k, fallback=False) for k in ("Terminal", "DBusActivatable", "Hidden")
        )
        or entry.get("Path")
    ):
        raise ValueError("This application uses its normal activation method.")
    # Accept the unambiguous desktop Exec subset. Other forms use the normal GIO path.
    raw = entry["Exec"]
    if "\\" in raw or "'" in raw:
        raise ValueError("This executable uses special desktop quoting.")
    argv = shlex.split(raw)
    if not argv or not re.fullmatch(r"(?:/usr/bin/)?[A-Za-z0-9_.+-]+", argv[0]):
        raise ValueError("Unsupported system launcher.")
    exe = trusted(Path("/usr/bin") / Path(argv[0]).name)
    args = []
    for word in argv[1:]:
        if word in ("%f", "%F", "%u", "%U"):
            continue  # ordinary launch without files
        if "%" in word or "\x00" in word:
            raise ValueError("Unsupported desktop field code.")
        args.append(word)
    # A general command runner, shell or interpreter has no unique app identity.
    # A packaged script is suitable: its fixed entry point is part of the permission.
    if SHARED_LAUNCHER.fullmatch(exe.name):
        raise ValueError("This launcher is shared by multiple applications.")
    if not os.access(exe, os.X_OK):
        raise ValueError("The application is not executable.")
    label = entry.get("Name", "").strip()
    if not label or len(label) > 128 or any(not c.isprintable() for c in label):
        raise ValueError("Invalid application name.")
    st = exe.stat()
    revision = (st.st_dev, st.st_ino, st.st_mtime_ns, st.st_ctime_ns, st.st_size)
    fields = [app, str(exe), executable_digest(exe, revision), args, label]
    key = hashlib.sha256(json.dumps(fields).encode()).hexdigest()
    return {"app": app, "name": label, "key": key, "argv": [str(exe), *args]}


def inventory():
    interfaces = {}
    for item in json.loads(command(["/usr/bin/ip", "-j", "address", "show", "up"])):
        name = item["ifname"]
        if not IFACE.fullmatch(name) or "LOOPBACK" in item["flags"]:
            continue
        addresses = []
        for a in item.get("addr_info", []):
            if a["family"] not in ("inet", "inet6") or a.get("scope") == "host":
                continue
            addr = ipaddress.ip_address(a["local"])
            if not (addr.is_loopback or addr.is_multicast or addr.is_unspecified):
                addresses.append(addr)
        if addresses:
            interfaces[name] = addresses
    return interfaces


def listeners(groups=None):
    found = []
    for family in (4, 6):
        lines = command(["/usr/bin/ss", f"-{family}", "-H", "-lnt", "-e", "--cgroup"]).splitlines()
        for line in lines:
            columns = line.split()
            if len(columns) < 6 or columns[0] != "LISTEN":
                continue
            group = next((x[7:] for x in columns[5:] if x.startswith("cgroup:")), "")
            if groups is not None and group not in groups:
                continue
            address, _, port = columns[3].rpartition(":")
            address, _, device = address.strip("[]").partition("%")
            address = address.rstrip("]")
            device = device.rstrip("]")
            if not port.isdigit() or not (0 < int(port) <= 65535):
                continue
            ip = (
                ipaddress.ip_address(address)
                if address != "*"
                else ipaddress.ip_address("::" if family == 6 else "0.0.0.0")
            )
            if ip.is_loopback or ip.is_multicast:
                continue
            found.append((group, family, ip, device, int(port)))
            if family == 6 and ip.is_unspecified and "v6only:0" in columns:
                # A v4 SYN must still resolve to this exact socket cgroup in the kernel.
                found.append((group, 4, ipaddress.ip_address("0.0.0.0"), device, int(port)))
    return found


def name_for(zone, family):
    return f"hsd_{zone}_{FAMILIES[family]}"


def rich(zone, family):
    return f'rule priority="32767" family="ipv{family}" destination ipset="{name_for(zone, family)}" protocol value="tcp" accept'


def nft_rules(grants, marks):
    # Firewalld's INPUT chain is filter + 10. Convert an unmarked packet to a
    # private tag only after routing and only for its original TCP opening SYN.
    # Its zone still evaluates all earlier firewall rules. Other packets pass through.
    lines = [
        f"destroy table inet {TABLE}",
        f"table inet {TABLE} {{",
        "set leases { type inet_service; flags timeout; timeout 12s; }",
        "chain classify { type filter hook input priority 9; policy accept;",
    ]
    for tag in marks.values():
        lines.append(f"meta mark {tag} meta mark set 0")
    for group, iface, address, port, zone in sorted(set(grants)):
        if (
            not IFACE.fullmatch(iface)
            or not UNIT.fullmatch(Path(group).name)
            or group != "/system.slice/" + Path(group).name
        ):
            raise ValueError("Unexpected listener scope.")
        ip = ipaddress.ip_address(address)
        # cgroupv2's level is counted from the root and compiled to the kernel cgroup ID.
        lines.append(
            f'iifname "{iface}" {"ip6" if ip.version == 6 else "ip"} daddr {ip} '
            f"tcp dport {port} tcp dport @leases tcp flags & (syn|ack) == syn "
            f'meta mark 0 socket cgroupv2 level 2 "{group[1:]}" meta mark set {marks[zone]}'
        )
    lines += ["}", "chain clear { type filter hook input priority 11; policy accept;"]
    for tag in marks.values():
        lines.append(f"meta mark {tag} meta mark set 0")
    lines += ["}", "}"]
    ports = sorted({port for _, _, _, port, _ in grants})
    if ports:
        lines.append(f"add element inet {TABLE} leases {{ " + ", ".join(map(str, ports)) + " }")
    return "\n".join(lines) + "\n"
