"""Small actual-backend initial policy/ordinary-source compatibility matrix."""

import argparse
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import subprocess
import tempfile
import time
import uuid

BASE = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location("pause_test", BASE / "pause-test.py")
pause = importlib.util.module_from_spec(spec)
spec.loader.exec_module(pause)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--label", required=True)
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("--probe", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--registry-modules", type=Path)
    args = parser.parse_args()
    if not args.label.replace("-", "").isalnum():
        raise ValueError("Invalid label")
    if args.registry_modules and (not args.registry_modules.is_dir() or
                                 not args.registry_modules.resolve().is_relative_to(args.build.resolve())):
        raise ValueError("Registry modules must be inside the private build")
    args.output.mkdir(parents=True, exist_ok=True)
    result_path = args.output / f"pause-admission-{args.label}.json"
    if result_path.exists():
        raise FileExistsError("Preserve old evidence; use a new label")
    results = []
    hashes = {str(path): hashlib.sha256(path.read_bytes()).hexdigest() for path in
              (BASE / "pause-probe.cpp", args.probe.resolve(), BASE / "pause-test.py", Path(__file__))}
    cases = [("empty", "HyprShelld", "", False),
             ("invalid-active", "HyprShelld", "active:not-a-uuid", False),
             ("invalid-paused", "HyprShelld", "paused:not-a-uuid", False),
             ("fresh-paused", "HyprShelld", "paused:" + str(uuid.uuid4()), False),
             ("unrelated-password", "password", "active:" + str(uuid.uuid4()), True)]
    for name, method, token, online in cases:
        result = {"name": name, "method": method, "token": token, "checks": [], "probe": [], "hashes": hashes,
                  "registry_modules": str(args.registry_modules.resolve()) if args.registry_modules else "empty",
                  "sanitizer_options": {key: os.environ[key] for key in ("ASAN_OPTIONS", "UBSAN_OPTIONS") if key in os.environ}}
        results.append(result)
        processes = []
        logs = []
        def check(check_name, passed, detail=None):
            result["checks"].append({"name": check_name, "passed": bool(passed), "detail": detail})
            print(f"{name} {check_name}: {bool(passed)}", flush=True)
        try:
            with tempfile.TemporaryDirectory(prefix="hsd-eds-admission-") as directory:
                root = Path(directory)
                for item in ("home", "config", "data", "cache", "state", "runtime", "empty"):
                    (root / item).mkdir(mode=0o700)
                native = args.build.resolve() / "src"
                env = {"PATH": "/usr/bin:/bin", "LANG": "C.UTF-8", "HOME": str(root / "home"),
                       "XDG_CONFIG_HOME": str(root / "config"), "XDG_DATA_HOME": str(root / "data"),
                       "XDG_CACHE_HOME": str(root / "cache"), "XDG_STATE_HOME": str(root / "state"),
                       "XDG_RUNTIME_DIR": str(root / "runtime"), "XDG_CONFIG_DIRS": str(root / "config"),
                       "XDG_DATA_DIRS": "/usr/share", "GSETTINGS_BACKEND": "memory", "GIO_USE_VFS": "local",
                       "TZ": "UTC", "DBUS_SYSTEM_BUS_ADDRESS": "unix:path=/nonexistent-hsd-system-bus",
                       "LD_LIBRARY_PATH": ":".join(str(native / item) for item in ("libedataserver", "camel",
                           "libebackend", "calendar/libecal", "calendar/libedata-cal", "private")),
                       "EDS_CAMEL_PROVIDER_DIR": str(root / "empty"),
                       "EDS_REGISTRY_MODULES": str(args.registry_modules.resolve() if args.registry_modules else root / "empty"),
                       "EDS_CALENDAR_MODULES": str(native / "calendar/backends/caldav"),
                       "EDS_TESTING": "1", "G_DEBUG": "fatal-warnings"}
                env.update(result["sanitizer_options"])
                config = root / "bus.conf"
                config.write_text('<busconfig><type>session</type><listen>unix:tmpdir=/tmp</listen>'
                    '<auth>EXTERNAL</auth><policy context="default"><allow send_destination="*"/>'
                    '<allow receive_sender="*"/><allow own="*"/></policy></busconfig>')
                bus = subprocess.Popen(["dbus-daemon", "--nofork", "--print-address=1", f"--config-file={config}"],
                    env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, start_new_session=True)
                processes.append(bus)
                address = pause.private_bus_address(bus)
                env["DBUS_SESSION_BUS_ADDRESS"] = address
                for binary, bus_name, flags in (("evolution-source-registry", "Sources5", []),
                                               ("evolution-calendar-factory", "Calendar8", ["-b", "0", "-r"])):
                    log = tempfile.TemporaryFile(mode="w+")
                    logs.append((binary, log))
                    child = subprocess.Popen([str(native / "services" / binary / binary), *flags], env=env,
                        stdout=log, stderr=subprocess.STDOUT, start_new_session=True)
                    processes.append(child)
                    subprocess.run(["gdbus", "wait", "--session", "--timeout", "10",
                        f"org.gnome.evolution.dataserver.{bus_name}"], env=env, timeout=12, check=True)
                with pause.PausePeer(root) as fixture:
                    probe = pause.Probe(fixture, env, False, token, logs, processes, result["probe"], method, probe_path=args.probe.resolve())
                    result["process_maps"] = {}
                    for child in processes[1:3]:
                        rows = Path(f"/proc/{child.pid}/maps").read_text().splitlines()
                        selected = sorted(set(row.split()[-1] for row in rows if any(term in row for term in
                            ("libedataserver-", "libedata-cal-", "libebackend-", "libecalbackendcaldav", "module-cache-reaper"))))
                        result["process_maps"][str(child.pid)] = selected
                        for filename in selected:
                            hashes[filename] = hashlib.sha256(Path(filename).read_bytes()).hexdigest()
                    if online:
                        deadline = time.monotonic() + 8
                        read = None
                        while time.monotonic() < deadline:
                            read = probe.command("read 0 fixture-event")
                            if read[1] == "ok": break
                            time.sleep(0.05)
                        check("ordinary-source-still-downloads", read is not None and read[1] == "ok")
                        create = probe.command("create 1 ordinary-created OrdinaryCompatibility")
                        check("ordinary-source-still-uploads", create[1] == "ok" and any(
                            b"UID:ordinary-created\r\n" in body for body in fixture.snapshot()[1].values()))
                        check("ordinary-source-has-no-managed-capability",
                              probe.command("cap 0 hsd-calendar-policy-v1")[1] == "no")
                    else:
                        probe.command("deny-lookup")
                        probe.command("auth active:" + str(uuid.uuid4()))
                        for index in (0, 1):
                            probe.command(f"refresh {index}")
                        create = probe.command("create 1 closed-created OfflinePolicy")
                        # Never-connected calendars have no observed write
                        # permission. The separate lifecycle test qualifies
                        # offline edits after successful writable connection.
                        check("never-connected-source-does-not-invent-write-permission",
                              create[1:] == ["failed", "e-client-error-quark:8"], create)
                        read = probe.command("read 0 closed-created")
                        check("rejected-create-not-falsely-persisted", read[1:] == ["failed", "e-cal-client-error-quark:1"], read)
                        time.sleep(0.3)
                        check("closed-source-no-network-even-with-credentials", not fixture.snapshot()[0], fixture.snapshot()[0])
                        if name == "fresh-paused":
                            capability = "hsd-paused-" + token.split(":")[1]
                            check("fresh-paused-explicit-ack", all(probe.command(f"cap {index} {capability}")[1] == "yes"
                                                                   for index in (0, 1)))
                    result["peer_requests"] = fixture.snapshot()[0]
                    probe.close()
        except Exception as error:
            result["exception"] = f"{type(error).__name__}: {error}"
            print(result["exception"], flush=True)
        finally:
            result["unexpected_process_exits"] = [child.returncode for child in processes
                                                  if child.poll() is not None and child.returncode != 0]
            for child in reversed(processes): pause.stop(child)
            result["processes_retired"] = all(child.poll() is not None for child in processes)
            result["logs_clean"] = True
            for log_name, log in logs:
                log.flush(); log.seek(0)
                content = log.read()
                result["logs_clean"] &= not bool(content)
                (args.output / f"pause-admission-{args.label}-{name}-{log_name}.log").write_text(content)
                log.close()
            result["passed"] = ("exception" not in result and all(row["passed"] for row in result["checks"])
                                and result["logs_clean"] and result["processes_retired"]
                                and not result["unexpected_process_exits"])
    result_path.write_text(json.dumps(results, indent=2) + "\n")
    return 0 if all(row["passed"] for row in results) else 1


if __name__ == "__main__":
    raise SystemExit(main())
