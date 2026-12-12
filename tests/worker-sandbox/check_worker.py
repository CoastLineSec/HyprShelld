#!/usr/bin/env python3
"""Exercise the fixed worker in an already running disposable HyprShelld desktop."""

import argparse
import json
import os
from pathlib import Path
import re
import selectors
import signal
import subprocess
import sys
import time


CONTROLLER = "/usr/lib/hyprshelld/qualification/worker_controller.py"
UNIT = re.compile(r"hyprshelld-worker-test-[a-zA-Z0-9-]+\.service")


def require(condition, description):
    if not condition:
        raise RuntimeError(description)


def property_value(unit, prop):
    result = subprocess.run(["systemctl", "--user", "show", unit, "--value", "--property", prop],
                            capture_output=True, text=True, timeout=5, check=True)
    return result.stdout.strip()


def shell_pids():
    return [int(property_value(unit, "MainPID")) for unit in ("hyprshelld.service", "hyprshelld-bard.service")]


def run_operation(identity, operation, expected=None, start=True):
    result = subprocess.run([sys.executable, CONTROLLER, *identity, operation],
                            capture_output=True, text=True, timeout=18)
    lines = result.stdout.splitlines()
    require((result.returncode == 0) == (expected is not None),
            f"{operation} exited {result.returncode}: {result.stderr.strip()}")
    has_unit = bool(lines and lines[0].startswith("UNIT ") and UNIT.fullmatch(lines[0][5:]))
    require(has_unit == start, f"unexpected {operation} unit state: {lines!r}")
    require(lines == ([lines[0]] if start else []) + ([expected] if expected is not None else []),
            f"unexpected {operation} response: {lines!r}")


def check_calculation(identity):
    original = shell_pids()
    require(all(pid > 1 for pid in original), "start the test desktop before running the checks")
    run_operation(identity, "sum", "SUM 42")
    run_operation(identity, "check", "ISOLATED")
    print("PASS offline sum and sandbox resource checks", flush=True)
    instance, digest = identity
    run_operation((instance, "0" * 64), "sum", start=False)
    run_operation(("50c82739-ffa7-4a1a-b26d-510e1bd44442", digest), "sum", start=False)
    run_operation(identity, "invalid")
    print("PASS stale identity, unrelated instance and malformed request rejected", flush=True)
    run_operation(identity, "crash")
    require(shell_pids() == original, "worker crash changed a shell service PID")
    run_operation(identity, "sum", "SUM 42")
    print("PASS worker crash preserves shell and bar and permits the next calculation", flush=True)


def wait_for_hold(process):
    data = b""
    with selectors.DefaultSelector() as selector:
        selector.register(process.stdout, selectors.EVENT_READ)
        deadline = time.monotonic() + 12
        while b"READY\n" not in data and len(data) < 256:
            require(selector.select(max(0, deadline - time.monotonic())), "timed out waiting for READY")
            part = os.read(process.stdout.fileno(), 256)
            require(part, f"worker ended before READY: {data!r}")
            data += part
    lines = data.decode("ascii").splitlines()
    require(len(lines) == 2 and lines[0].startswith("UNIT ") and UNIT.fullmatch(lines[0][5:])
            and lines[1] == "READY", f"unexpected hold response: {lines!r}")
    return lines[0][5:]


def start_time(pid):
    try:
        # Field 22 of /proc/PID/stat follows a process name enclosed in parentheses.
        return Path(f"/proc/{pid}/stat").read_text().rsplit(") ", 1)[1].split()[19]
    except (FileNotFoundError, ProcessLookupError):
        return None


def inspect_worker(unit):
    relative = Path(property_value(unit, "ControlGroup"))
    require(relative.is_absolute() and relative.name == unit, "missing worker cgroup")
    group = Path("/sys/fs/cgroup") / relative.relative_to("/")
    limits = {key: (group / key).read_text().strip() for key in ("memory.max", "memory.swap.max", "pids.max", "cpu.max")}
    quota, period = map(int, limits["cpu.max"].split())
    require(0 < int(limits["memory.max"]) <= 64 * 1024 * 1024 and limits["memory.swap.max"] == "0"
            and 0 < int(limits["pids.max"]) <= 12 and 0 < quota <= period // 4, f"incomplete kernel limits: {limits}")
    require(property_value(unit, "KillMode") == "control-group" and
            "hyprshelld.service" in property_value(unit, "PartOf").split() and
            "hyprshelld.service" in property_value(unit, "Requisite").split(), "missing shell ownership")
    pids = {int(pid): start_time(pid) for pid in (group / "cgroup.procs").read_text().split()}
    require(len(pids) >= 3 and all(pids.values()), f"missing live process tree in {unit}")
    # Snapshot kernel state before the external action; the user manager can collect the unit immediately.
    print(json.dumps({"cgroup": str(relative), "limits": limits, "pids": pids}), flush=True)
    return group, pids


def check_stop(identity, action):
    original = shell_pids()
    require(all(pid > 1 for pid in original), "start the test desktop before running the checks")
    process = subprocess.Popen([sys.executable, CONTROLLER, *identity, "hold"], stdout=subprocess.PIPE, bufsize=0)
    paused = False
    try:
        unit = wait_for_hold(process)
        group, pids = inspect_worker(unit)
        if action == "shell":
            # This observer stays paused while systemd stops the worker. The
            # cgroup must empty independently of the controller's cleanup path.
            process.send_signal(signal.SIGSTOP)
            paused = True
            deadline = time.monotonic() + 2
            while time.monotonic() < deadline:
                if re.search(r"^State:\s+T", Path(f"/proc/{process.pid}/status").read_text(), re.M):
                    break
                time.sleep(0.02)
            else:
                raise RuntimeError("could not suspend the qualification controller")
        print(f"READY {action}", flush=True)
        if action == "disable":
            require(process.wait(timeout=28) != 0, "held worker produced a successful result after cancellation")
        deadline = time.monotonic() + (28 if paused else 4)
        while any(start_time(pid) == ticks for pid, ticks in pids.items()) and time.monotonic() < deadline:
            time.sleep(0.05)
        require(all(start_time(pid) != ticks for pid, ticks in pids.items()), "a member of the worker group survived")
        if group.exists():
            require("populated 0" in (group / "cgroup.events").read_text(), "the worker cgroup is still populated")
        if paused:
            process.send_signal(signal.SIGCONT)
            paused = False
            require(process.wait(timeout=5) != 0, "held worker returned success after shell stop")
        run_operation(identity, "sum", start=False)
        if action == "disable":
            require(shell_pids() == original, "disabling the fixture affected shell services")
        else:
            require(property_value("hyprshelld.service", "ActiveState") == "inactive", "the coordinator is still active")
        print(f"PASS {action} removed the process group and blocked a new invocation", flush=True)
    finally:
        if paused:
            process.send_signal(signal.SIGCONT)
        if process.poll() is None:
            process.terminate()
            process.wait(timeout=5)
        process.stdout.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("instance_id")
    parser.add_argument("package_digest")
    parser.add_argument("--await-stop", choices=["disable", "shell"],
                        help="wait for the tester to disable the fixture or stop the disposable shell")
    args = parser.parse_args()
    identity = (args.instance_id, args.package_digest)
    if args.await_stop:
        check_stop(identity, args.await_stop)
    else:
        check_calculation(identity)


if __name__ == "__main__":
    main()
