#!/usr/bin/env python3
"""Run local calendar integration against disposable EDS processes and state."""

import os
from pathlib import Path
import signal
import subprocess
import sys
import tempfile


def stop(process):
    if process.poll() is None:
        os.killpg(process.pid, signal.SIGTERM)
        try:
            process.wait(timeout=5)
        except subprocess.TimeoutExpired:
            os.killpg(process.pid, signal.SIGKILL)
            process.wait(timeout=5)


def main():
    executable = Path(sys.argv[1]).resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="hsd-calendar-") as directory:
        root = Path(directory)
        paths = {name: root / name for name in ("home", "config", "data", "cache", "state", "runtime")}
        for path in paths.values():
            path.mkdir(mode=0o700)
        env = {key: value for key, value in os.environ.items()
               if key in ("PATH", "LD_LIBRARY_PATH", "LANG", "LC_ALL", "ASAN_OPTIONS", "UBSAN_OPTIONS")}
        env.update({"HOME": str(paths["home"]), "XDG_CONFIG_HOME": str(paths["config"]),
                    "XDG_DATA_HOME": str(paths["data"]), "XDG_CACHE_HOME": str(paths["cache"]),
                    "XDG_STATE_HOME": str(paths["state"]), "XDG_RUNTIME_DIR": str(paths["runtime"]),
                    "XDG_CONFIG_DIRS": str(paths["config"]), "XDG_DATA_DIRS": "/usr/share",
                    "DBUS_SYSTEM_BUS_ADDRESS": "unix:path=/nonexistent-hsd-system-bus",
                    "GSETTINGS_BACKEND": "memory", "GIO_USE_VFS": "local", "TZ": "UTC",
                    "HYPRSHELLD_CALENDAR_ISOLATED_TEST": "1"})
        config = root / "bus.conf"
        config.write_text("""<busconfig><type>session</type><listen>unix:tmpdir=/tmp</listen>
<auth>EXTERNAL</auth><policy context="default"><allow send_destination="*"/>
<allow receive_sender="*"/><allow own="*"/></policy></busconfig>""")
        processes = []
        logs = []
        try:
            bus = subprocess.Popen(["dbus-daemon", "--nofork", "--print-address=1", f"--config-file={config}"],
                                   env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                   text=True, start_new_session=True)
            processes.append(bus)
            address = bus.stdout.readline().strip()
            if not address.startswith("unix:"):
                raise RuntimeError("The isolated D-Bus daemon did not start")
            env["DBUS_SESSION_BUS_ADDRESS"] = address
            def start_services():
                for command, name in (("/usr/lib/evolution-source-registry", "Sources5"),
                                      ("/usr/lib/evolution-calendar-factory", "Calendar8")):
                    log = (root / f"{name}-{len(logs)}.log").open("w+")
                    logs.append(log)
                    service = subprocess.Popen([command], env=env, stdout=log, stderr=subprocess.STDOUT,
                                               start_new_session=True)
                    processes.append(service)
                    subprocess.run(["gdbus", "wait", "--session", "--timeout", "10",
                                    f"org.gnome.evolution.dataserver.{name}"], env=env, timeout=15, check=True)

            if len(sys.argv) == 2:
                env["HYPRSHELLD_CALENDAR_RESTART_PHASE"] = "unavailable"
                unavailable = subprocess.run([str(executable), "unavailableServiceRetries"],
                                             env=env, timeout=60)
                del env["HYPRSHELLD_CALENDAR_RESTART_PHASE"]
                if unavailable.returncode:
                    return unavailable.returncode
            start_services()
            result = subprocess.run([str(executable), *sys.argv[2:]], env=env, timeout=150)
            if result.returncode == 0 and len(sys.argv) == 2:
                for phase in ("seed", "verify"):
                    env["HYPRSHELLD_CALENDAR_RESTART_PHASE"] = phase
                    result = subprocess.run([str(executable), "localServiceRestartPersistence"],
                                            env=env, timeout=60)
                    if result.returncode:
                        break
                    if phase == "seed":
                        for service in reversed(processes[1:]):
                            stop(service)
                        start_services()
            if result.returncode:
                for log in logs:
                    log.flush(); log.seek(0)
                    print(log.read(), file=sys.stderr)
            return result.returncode
        finally:
            for process in reversed(processes):
                stop(process)
            for log in logs:
                log.close()


if __name__ == "__main__":
    raise SystemExit(main())
