#!/usr/bin/python3
"""Run the fixed worker in a disposable HyprShelld qualification session."""

import argparse
import hashlib
import json
import os
import re
import signal
import sys
import uuid
from contextlib import ExitStack

COORDINATOR = "org.hyprshelld.Coordinator1"
SHELL_UNIT = "hyprshelld.service"
PLAN_PATH = "/org/hyprshelld/Coordinator1/Components"
RUNTIME = "org.hyprshelld.ComponentRuntime1"
PROPERTIES = "org.freedesktop.DBus.Properties"
SYSTEMD = "org.freedesktop.systemd1"
MANAGER = SYSTEMD + ".Manager"
MANAGER_PATH = "/org/freedesktop/systemd1"
RUNNER = "/usr/lib/hyprshelld/qualification/hyprshelld-worker-runner"
COMPONENT = "org.example.worker-test"
MAX_PLAN = 4 * 1024 * 1024

# Fixture operations, never package commands or caller-provided bytes.
EXCHANGES = {
    "sum": (b"SUM 19 23\n", b"SUM 42\n"),
    "check": (b"CHECK\n", b"ISOLATED\n"),
    "hold": (b"HOLD\n", b"READY\n"),
    "crash": (b"CRASH\n", None),
    "invalid": (b"SUM 1 2\nSUM 3 4\n", None),
}


def matches_plan(data, digest, instance, package):
    if len(data) > MAX_PLAN or hashlib.sha256(data).hexdigest() != digest:
        return False
    plan = json.loads(data)
    row = plan["instances"].get(instance)
    if not row or plan["formatVersion"] != 2:
        return False
    regions = plan["layouts"]["bars"]["main"]["regions"]
    return (row["componentId"] == COMPONENT and row["componentType"] == "bar-widget"
            and row["packageDigest"] == package and row["runtime"]["kind"] == "declarative-v1"
            and sum(regions[key].count(instance) for key in ("start", "center", "end")) == 1)


class PlanLease:
    """Bind one calculation to one authoritative plan and one coordinator process."""

    def __init__(self, bus, instance, package):
        self.bus = bus
        self.instance = instance
        self.package = package
        self.manager = bus.get_name_owner(SYSTEMD)
        self.owner = bus.get_name_owner(COORDINATOR)
        self.digest = None

    def call(self, destination, path, interface, method, signature="", args=()):
        return self.bus.call_blocking(destination, path, interface, method, signature, args,
                                      timeout=3, byte_arrays=True)

    def manager_call(self, method, signature="", args=()):
        return self.call(self.manager, MANAGER_PATH, MANAGER, method, signature, args)

    def verify(self):
        if (self.bus.get_name_owner(COORDINATOR) != self.owner
                or self.bus.get_name_owner(SYSTEMD) != self.manager):
            raise ValueError("service owner changed")

        path = self.manager_call("GetUnit", "s", (SHELL_UNIT,))
        state = self.call(self.manager, path, PROPERTIES, "Get", "ss", (SYSTEMD + ".Unit", "ActiveState"))
        pid = self.call(self.manager, path, PROPERTIES, "Get", "ss", (SYSTEMD + ".Service", "MainPID"))
        owner_pid = self.call("org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
                              "GetConnectionUnixProcessID", "s", (self.owner,))
        if state != "active" or not pid or pid != owner_pid:
            raise ValueError("the bus peer does not own the active coordinator unit")

        props = self.call(self.owner, PLAN_PATH, PROPERTIES, "GetAll", "s", (RUNTIME,))
        digest = props["SurfacePlanDigest"]
        revision = props["SurfacePlanRevision"]
        if (props["SurfacePlanState"] != "authoritative" or props["ThirdPartySafeMode"]
                or not revision or (self.digest is not None and self.digest != digest)):
            raise ValueError("widget plan unavailable or changed")
        data, reply_digest = self.call(self.owner, PLAN_PATH, RUNTIME, "GetSurfacePlan", "t", (revision,))
        if digest != reply_digest or not matches_plan(bytes(data), digest, self.instance, self.package):
            raise ValueError("the requested widget is inactive or has different content")
        if self.bus.get_name_owner(COORDINATOR) != self.owner:
            raise ValueError("coordinator was replaced during the plan read")
        self.digest = digest


def worker_properties(dbus, input_fd, output_fd):
    return [
        ("Description", "HyprShelld offline worker qualification"),
        ("Type", "oneshot"),
        ("ExecStart", dbus.Array([(RUNNER, [RUNNER], False)], signature="(sasb)")),
        ("Slice", "session-hyprshelld.slice"),
        ("After", dbus.Array([SHELL_UNIT], signature="s")),
        ("Requisite", dbus.Array([SHELL_UNIT], signature="s")),
        ("PartOf", dbus.Array([SHELL_UNIT], signature="s")),
        ("KillMode", "control-group"),
        ("CollectMode", "inactive-or-failed"),
        # The entire computation, including a held child, is the oneshot start job.
        ("TimeoutStartUSec", dbus.UInt64(45_000_000)),
        ("TimeoutStopUSec", dbus.UInt64(1_000_000)),
        ("MemoryMax", dbus.UInt64(64 * 1024 * 1024)),
        ("MemorySwapMax", dbus.UInt64(0)),
        ("TasksMax", dbus.UInt64(12)),
        ("CPUQuotaPerSecUSec", dbus.UInt64(250_000)),
        ("LimitCORE", dbus.UInt64(0)),
        ("NoNewPrivileges", True),
        ("UMask", dbus.UInt32(0o077)),
        ("UnsetEnvironment", dbus.Array(["LD_PRELOAD", "LD_AUDIT", "LD_LIBRARY_PATH"], signature="s")),
        ("StandardInputFileDescriptor", dbus.types.UnixFd(input_fd)),
        ("StandardOutputFileDescriptor", dbus.types.UnixFd(output_fd)),
        ("StandardError", "null"),
    ]


def run(instance, package, operation):
    import dbus
    from dbus.mainloop.glib import DBusGMainLoop
    from gi.repository import GLib, GLibUnix

    DBusGMainLoop(set_as_default=True)
    bus = dbus.SessionBus()
    lease = PlanLease(bus, instance, package)
    unit = f"hyprshelld-worker-test-{uuid.uuid4().hex}.service"
    loop = GLib.MainLoop()
    job = None
    outcome = None
    received = bytearray()
    command, expected = EXCHANGES[operation]
    eof = False
    job_done = False

    def finish(success):
        nonlocal outcome
        if outcome is None:
            outcome = success
            loop.quit()
        return False

    def deliver_if_complete():
        if not (eof and job_done):
            return
        if operation == "hold" or expected is None or received != expected:
            finish(False)
            return
        lease.verify()
        print(expected.decode("ascii").strip(), flush=True)
        finish(True)

    def read_worker(_fd, _flags):
        nonlocal eof
        try:
            chunk = os.read(output, 64)
            if not chunk:
                eof = True
                deliver_if_complete()
                return False
            received.extend(chunk)
            if expected is None or not expected.startswith(received):
                return finish(False)
            if operation == "hold" and received == expected:
                lease.verify()
                print("READY", flush=True)
        except (OSError, ValueError, KeyError, dbus.DBusException):
            return finish(False)
        return True

    def job_removed(_job_id, path, name, result):
        nonlocal job_done
        if name != unit or path != job:
            return
        if result != "done":
            finish(False)
            return
        job_done = True
        try:
            deliver_if_complete()
        except (ValueError, KeyError, dbus.DBusException):
            finish(False)

    def plan_changed(interface, changed, invalidated):
        if interface != RUNTIME:
            return
        pinned = {"SurfacePlanRevision", "SurfacePlanState", "SurfacePlanDigest", "ThirdPartySafeMode"}
        if (pinned.intersection(invalidated)
                or changed.get("SurfacePlanDigest", lease.digest) != lease.digest
                or changed.get("SurfacePlanState", "authoritative") != "authoritative"
                or changed.get("ThirdPartySafeMode", False)):
            finish(False)

    def owner_changed(name, old, _new):
        if (name, old) in ((COORDINATOR, lease.owner), (SYSTEMD, lease.manager)):
            finish(False)

    bus.add_signal_receiver(owner_changed, "NameOwnerChanged", "org.freedesktop.DBus", "org.freedesktop.DBus",
                            "/org/freedesktop/DBus")
    bus.add_signal_receiver(plan_changed, "PropertiesChanged", PROPERTIES, lease.owner, PLAN_PATH)
    bus.add_signal_receiver(job_removed, "JobRemoved", MANAGER, lease.manager, MANAGER_PATH)
    lease.manager_call("Subscribe")
    lease.verify()
    with ExitStack() as pipes:
        output, writer = os.pipe2(os.O_CLOEXEC)
        pipes.callback(os.close, output)
        attempted = False
        try:
            with os.fdopen(writer, "wb", buffering=0) as result_pipe:
                reader, sender = os.pipe2(os.O_CLOEXEC)
                with os.fdopen(reader, "rb") as input_pipe, os.fdopen(sender, "wb") as request_pipe:
                    props = worker_properties(dbus, input_pipe.fileno(), result_pipe.fileno())
                    attempted = True
                    job = lease.manager_call("StartTransientUnit", "ssa(sv)a(sa(sv))", (unit, "fail", props, []))
                    # The UnixFd wrappers own duplicates. Release them before waiting for EOF.
                    del props
                    lease.verify()
                    request_pipe.write(command)
            print("UNIT", unit, flush=True)
            GLib.io_add_watch(output, GLib.PRIORITY_DEFAULT, GLib.IO_IN | GLib.IO_HUP | GLib.IO_ERR, read_worker)
            GLib.timeout_add_seconds(50, lambda: finish(False))
            GLibUnix.signal_add(GLib.PRIORITY_DEFAULT, signal.SIGTERM, lambda: finish(False))
            loop.run()
        finally:
            # StartTransientUnit may have succeeded even if its reply timed out.
            if attempted:
                try:
                    lease.manager_call("StopUnit", "ss", (unit, "replace"))
                except dbus.DBusException as exc:
                    if exc.get_dbus_name() != SYSTEMD + ".NoSuchUnit":
                        raise
    return outcome is True


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("instance", type=uuid.UUID)
    parser.add_argument("package_digest")
    parser.add_argument("operation", choices=EXCHANGES)
    args = parser.parse_args()
    if not re.fullmatch("[0-9a-f]{64}", args.package_digest):
        parser.error("the installed package digest must be a lowercase SHA-256 value")
    try:
        import dbus
        return 0 if run(str(args.instance), args.package_digest, args.operation) else 1
    except (dbus.DBusException, KeyError, ValueError, OSError) as exc:
        print(f"Worker unavailable: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
