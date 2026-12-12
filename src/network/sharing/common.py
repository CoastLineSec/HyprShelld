"""Bounded system calls for the network sharing helper."""

import contextlib
import fcntl
import json
import os
import re
import stat
import subprocess
import tempfile
import time
from pathlib import Path

from gi.repository import Gio, GLib

NM = "org.freedesktop.NetworkManager"
NMP = "/org/freedesktop/NetworkManager"
IWD = "net.connman.iwd"
NET = "org.freedesktop.network1"
RUNTIME = Path("/run/hyprshelld-network-sharing")
STORE = Path("/var/lib/hyprshelld-network-sharing")
V = GLib.Variant


class Unavailable(Exception):
    pass


def need(condition, message):
    if not condition:
        raise Unavailable(message)


def command(*argv, data=None, timeout=15):
    try:
        p = subprocess.run(
            argv,
            input=data,
            capture_output=True,
            check=False,
            env={"LC_ALL": "C", "PATH": "/usr/bin", "SYSTEMD_PAGER": "cat"},
            timeout=timeout,
        )
    except (OSError, subprocess.TimeoutExpired):
        raise Unavailable(f"{Path(argv[0]).name} is unavailable or did not respond.") from None
    need(p.returncode == 0, f"{Path(argv[0]).name} could not complete this change.")
    return p.stdout.decode()


def call(service, path, interface, method, signature=None, args=(), *, interactive=False):
    try:
        result = Gio.bus_get_sync(Gio.BusType.SYSTEM, None).call_sync(
            service,
            path,
            interface,
            method,
            V(signature, args) if signature else None,
            None,
            Gio.DBusCallFlags.NO_AUTO_START
            | (Gio.DBusCallFlags.ALLOW_INTERACTIVE_AUTHORIZATION if interactive else Gio.DBusCallFlags.NONE),
            55000 if interactive else 10000,
            None,
        )
        return result.unpack()
    except GLib.Error as exc:
        remote = Gio.DBusError.get_remote_error(exc) or ""
        if any(x in remote for x in ("Denied", "NotAuthorized", "Permission")):
            raise Unavailable("Authorization to manage this connection was denied.") from None
        raise Unavailable(f"{service} could not complete {method}.") from None


def owner(service):
    bus = "org.freedesktop.DBus"
    if not call(bus, "/org/freedesktop/DBus", bus, "NameHasOwner", "(s)", (service,))[0]:
        return ""
    return call(bus, "/org/freedesktop/DBus", bus, "GetNameOwner", "(s)", (service,))[0]


def props(service, path, interface):
    return call(service, path, "org.freedesktop.DBus.Properties", "GetAll", "(s)", (interface,))[0]


def valid_if(name):
    need(
        isinstance(name, str) and re.fullmatch(r"[a-zA-Z0-9_][a-zA-Z0-9_.-]{0,14}", name),
        "Select a valid network adapter.",
    )
    return name


def ident(text, pattern):
    need(isinstance(text, str) and re.fullmatch(pattern, text), "The selected network resource is invalid.")
    return text


def root():
    need(os.getuid() == 0 and os.geteuid() == 0, "Administrative authorization is required.")
    uid = os.environ.get("PKEXEC_UID", "0")
    need(re.fullmatch(r"[0-9]{1,10}", uid), "The caller could not be identified.")
    return int(uid)


def directory(path, mode):
    try:
        path.mkdir(mode=mode)
    except FileExistsError:
        pass
    else:
        # Service umasks must not hide network files from networkd.
        path.chmod(mode)
    info = path.lstat()
    need(
        stat.S_ISDIR(info.st_mode) and info.st_uid == 0 and not info.st_mode & 0o022,
        "The system network storage is unsafe.",
    )


def put(path, data, mode):
    fd, tmp = tempfile.mkstemp(dir=path.parent, prefix=".hyprshelld-")
    try:
        with os.fdopen(fd, "w") as f:
            f.write(data)
            f.flush()
            os.fchmod(f.fileno(), mode)
            os.fsync(f.fileno())
        os.replace(tmp, path)
    finally:
        Path(tmp).unlink(missing_ok=True)


def jsonfile(path):
    return json.loads(path.read_text())


def write_json(path, value, mode=0o600):
    put(path, json.dumps(value, separators=(",", ":")), mode)


@contextlib.contextmanager
def mutation():
    directory(RUNTIME, 0o755)
    with (RUNTIME / "operations.lock").open("a") as f:
        fcntl.flock(f.fileno(), fcntl.LOCK_EX)
        yield


def wait_for(test, seconds, message):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        if test():
            return
        time.sleep(0.2)
    raise Unavailable(message)


def nm_devices():
    service = owner(NM)
    if not service:
        return {}
    result = {}
    for path in props(service, NMP, NM)["Devices"]:
        data = props(service, path, NM + ".Device")
        if data["Managed"]:
            result[data["Interface"]] = (service, path, data)
    return result


def iwd_devices():
    service = owner(IWD)
    if not service:
        return {}
    objs = call(service, "/", "org.freedesktop.DBus.ObjectManager", "GetManagedObjects")[0]
    result = {}
    for path, interfaces in objs.items():
        d = interfaces.get(IWD + ".Device", {})
        if d:
            adapter = objs.get(d.get("Adapter"), {}).get(IWD + ".Adapter", {})
            result[d["Name"]] = (service, path, d, adapter)
    return result


def nm_actives(service):
    return {
        p: props(service, p, NM + ".Connection.Active")
        for p in props(service, NMP, NM).get("ActiveConnections", [])
    }


def profile_directory(uid, *, create=False):
    path = STORE / str(uid)
    if create:
        directory(STORE, 0o711)
        directory(path, 0o700)
        if uid != 0:
            command("/usr/bin/setfacl", "-m", f"u:{uid}:rx", "--", str(path))
    return path


def stored(uid=None):
    path = profile_directory(os.getuid() if uid is None else uid)
    if not path.is_dir():
        return {}
    return records(path)


def sessions():
    if not RUNTIME.is_dir():
        return {}
    return records(RUNTIME)


def records(path):
    result = {}
    for item in path.glob("*.info"):
        try:
            result[item.stem] = jsonfile(item)
        except FileNotFoundError:
            continue  # A session ended during this read.
    return result


def instance(key, verb):
    ident(key, r"(?:ap|wg)-[0-9a-f]{12}")
    command(
        "/usr/bin/systemctl",
        "--system",
        "--no-ask-password",
        verb,
        "--",
        f"hyprshelld-network-sharing@{key}.service",
        timeout=90,
    )


def active_session(key):
    return jsonfile(RUNTIME / (key + ".info"))


def stop_and_clean(key, release):
    instance(key, "stop")
    marker = RUNTIME / (key + ".info")
    if marker.exists():
        # A caller may have exited between saving the descriptor and starting the unit.
        release(key, jsonfile(marker))
        marker.unlink(missing_ok=True)


def start_session(key, release):
    failure = RUNTIME / (key + ".failure")
    try:
        instance(key, "start")
    except Unavailable:
        stop_and_clean(key, release)
        if failure.exists():
            raise Unavailable(failure.read_text()[:512]) from None
        raise
    finally:
        failure.unlink(missing_ok=True)


def networkd_ready():
    if not owner(NET):
        return False
    try:
        version = re.match(r"systemd (\d+)", command("/usr/bin/networkctl", "--version"))
        return bool(version and int(version[1]) >= 262)
    except Unavailable:
        return False
