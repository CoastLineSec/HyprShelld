#!/usr/bin/env python3
"""Connected-calendar tests: synthetic TLS peer, private EDS and private D-Bus.

Requires an explicit qualified EDS build. Does not replace system libraries,
activate host services or access personal calendar/keyring state.
"""
import argparse
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import queue
import shutil
import signal
import subprocess
import tempfile
import threading

ROOT = Path(__file__).resolve().parents[1]
fixture_path = ROOT / "packaging/eds/tests/calendar_caldav_fixture.py"
spec = importlib.util.spec_from_file_location("hsd_calendar_peer", fixture_path)
fixture_module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(fixture_module)


def stop(process):
    if process.poll() is None:
        os.killpg(process.pid, signal.SIGTERM)
        try:
            process.wait(timeout=5)
        except subprocess.TimeoutExpired:
            os.killpg(process.pid, signal.SIGKILL)
            process.wait(timeout=5)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("--test", type=Path, required=True)
    parser.add_argument("--module", type=Path, required=True)
    parser.add_argument("--output", type=Path)
    parser.add_argument("--stock-backend", action="store_true",
                        help="Negative test: isolated installed EDS services/libraries with patched client")
    args = parser.parse_args()
    build = args.build.resolve(strict=True)
    native = build / "src"
    executable = args.test.resolve(strict=True)
    module = args.module.resolve(strict=True)
    if not (build / "CMakeCache.txt").is_file():
        raise ValueError("Pass the explicitly qualified private EDS CMake build")
    records = {"build": str(build), "executable": str(executable),
               "stock_backend": args.stock_backend, "checks": {}}
    if args.output and args.output.exists():
        raise FileExistsError("Preserve earlier evidence; choose a new output file")
    records["hashes"] = {str(path): hashlib.sha256(path.read_bytes()).hexdigest()
                         for path in (executable, module, Path(__file__).resolve())}
    processes, logs = [], []
    restart_thread = None
    restart_stop = threading.Event()
    restart_failures = []
    result = 1
    with tempfile.TemporaryDirectory(prefix="hsd-connected-") as temporary:
        directory = Path(temporary)
        paths = {name: directory / name for name in ("home", "config", "data", "cache", "state", "runtime")}
        for path in paths.values():
            path.mkdir(mode=0o700)
        empty = directory / "empty-providers"
        empty.mkdir(mode=0o700)
        modules = directory / "calendar-modules"
        modules.mkdir(mode=0o700)
        installed_lib = Path(subprocess.check_output(
            ["pkg-config", "--variable=privlibdir", "evolution-data-server-1.2"], text=True).strip())
        installed_exec = Path(subprocess.check_output(
            ["pkg-config", "--variable=privlibexecdir", "evolution-data-server-1.2"], text=True).strip())
        if args.stock_backend:
            private_pc = native / "libedataserver/libedataserver-1.2.pc"
            installed_version = subprocess.check_output(
                ["pkg-config", "--modversion", "libedataserver-1.2"], text=True).strip()
            private_version = subprocess.check_output(
                ["pkg-config", "--modversion", str(private_pc)], text=True).strip()
            if installed_version != private_version:
                raise ValueError("Stock-backend negative test requires matching EDS versions")
        for backend in ("caldav", "file"):
            source = (native / f"calendar/backends/{backend}/libecalbackend{backend}.so").resolve(strict=True)
            if args.stock_backend:
                source = (installed_lib / f"calendar-backends/libecalbackend{backend}.so").resolve(strict=True)
                records["hashes"][str(source)] = hashlib.sha256(source.read_bytes()).hexdigest()
            if backend == "caldav":
                caldav_backend = source
            (modules / source.name).symlink_to(source)
        # EDS appends the module path relative to its install prefix even for
        # the user-data extension directory (the API prose omits that suffix).
        # Read this build's metadata instead of assuming a host lib/lib64 path.
        pc = "libedataserver-1.2" if args.stock_backend else native / "libedataserver/libedataserver-1.2.pc"
        prefix = Path(subprocess.check_output(
            ["pkg-config", "--variable=prefix", str(pc)], text=True).strip())
        module_dir = Path(subprocess.check_output(
            ["pkg-config", "--variable=credentialmoduledir", str(pc)], text=True).strip())
        suffix = module_dir.relative_to(prefix)
        if not prefix.is_absolute() or ".." in suffix.parts or not suffix.parts:
            raise ValueError("Private EDS credential module path must be below its prefix")
        credentials = paths["data"] / "evolution/modules" / suffix
        credentials.mkdir(parents=True, mode=0o700)
        shutil.copy2(module, credentials / module.name)
        env = {"PATH": "/usr/bin:/bin", "LANG": "C.UTF-8", "HOME": str(paths["home"]),
               "XDG_CONFIG_HOME": str(paths["config"]), "XDG_DATA_HOME": str(paths["data"]),
               "XDG_CACHE_HOME": str(paths["cache"]), "XDG_STATE_HOME": str(paths["state"]),
               "XDG_RUNTIME_DIR": str(paths["runtime"]), "XDG_CONFIG_DIRS": str(paths["config"]),
               "XDG_DATA_DIRS": "/usr/share", "GSETTINGS_BACKEND": "memory", "GIO_USE_VFS": "local",
               "TZ": "UTC", "DBUS_SYSTEM_BUS_ADDRESS": "unix:path=/nonexistent-hsd-system-bus",
               "EDS_CAMEL_PROVIDER_DIR": str(empty), "EDS_CALENDAR_MODULES": str(modules),
               "EDS_REGISTRY_MODULES": str(native / "modules/cache-reaper"), "EDS_TESTING": "1",
               "G_DEBUG": "fatal-warnings", "QT_QPA_PLATFORM": "offscreen",
               "HYPRSHELLD_CALENDAR_ISOLATED_TEST": "1", "HSD_ACCOUNTS_CALENDAR_TEST": "1",
               "LD_LIBRARY_PATH": ":".join(str(native / path) for path in (
                   "libedataserver", "camel", "libebackend", "calendar/libecal", "calendar/libedata-cal", "private"))}
        for key in ("ASAN_OPTIONS", "UBSAN_OPTIONS"):
            if key in os.environ:
                env[key] = os.environ[key]
        if args.stock_backend:
            env["HSD_ACCOUNTS_CALENDAR_STOCK_TEST"] = "1"
        restart_dir = directory / "factory-control"
        restart_dir.mkdir(mode=0o700)
        if not args.stock_backend:
            env["HSD_CALENDAR_FACTORY_RESTART_DIR"] = str(restart_dir)
        bus_config = directory / "bus.conf"
        bus_config.write_text('<busconfig><type>session</type><listen>unix:tmpdir=/tmp</listen>'
            '<auth>EXTERNAL</auth><policy context="default"><allow send_destination="*"/>'
            '<allow receive_sender="*"/><allow own="*"/></policy></busconfig>')
        try:
            bus = subprocess.Popen(["dbus-daemon", "--nofork", "--print-address=1", f"--config-file={bus_config}"],
                env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, start_new_session=True)
            processes.append(bus)
            messages = queue.Queue()
            threading.Thread(target=lambda: messages.put(bus.stdout.readline()), daemon=True).start()
            address = messages.get(timeout=10).strip()
            if not address.startswith("unix:"):
                raise RuntimeError("Private D-Bus startup failed")
            env["DBUS_SESSION_BUS_ADDRESS"] = address
            service_env = dict(env)
            if args.stock_backend:
                # In particular libedata-cal must be stock: a patched meta
                # backend underneath a stock CalDAV .so is not this negative.
                service_env.pop("LD_LIBRARY_PATH")
                service_env["EDS_REGISTRY_MODULES"] = str(empty)
            services = []
            for service, bus_name, flags in (("evolution-source-registry", "Sources5", []),
                                            ("evolution-calendar-factory", "Calendar8", ["-b", "0", "-r"])):
                log = tempfile.TemporaryFile(mode="w+")
                logs.append((bus_name, log))
                binary = native / f"services/{service}/{service}"
                if args.stock_backend:
                    # Arch installs the executables one level above EDS's
                    # advertised private directory. Both candidates derive
                    # from the installed pkg-config prefix, not caller input.
                    candidates = (installed_exec / service, installed_exec.parent / service)
                    binary = next((path.resolve(strict=True) for path in candidates if path.is_file()), None)
                    if binary is None:
                        raise FileNotFoundError(f"Installed EDS executable unavailable: {service}")
                process = subprocess.Popen([str(binary), *flags], env=service_env, stdout=log,
                    stderr=subprocess.STDOUT, start_new_session=True)
                processes.append(process)
                services.append((bus_name, process))
                subprocess.run(["gdbus", "wait", "--session", "--timeout", "10",
                    f"org.gnome.evolution.dataserver.{bus_name}"], env=env, timeout=12, check=True)
            def factory_control():
                try:
                    while not (restart_dir / "stop").exists():
                        if restart_stop.wait(0.025):
                            return
                    # The target is the captured subprocess we created, never a
                    # PID obtained from a file, environment variable or caller.
                    stop(services[1][1])
                    (restart_dir / "stopped").touch(mode=0o600)
                    while not (restart_dir / "start").exists():
                        if restart_stop.wait(0.025):
                            return
                    if restart_stop.is_set():
                        return
                    factory_log = tempfile.TemporaryFile(mode="w+")
                    logs.append(("Calendar8-restarted", factory_log))
                    factory = subprocess.Popen([str(native / "services/evolution-calendar-factory/evolution-calendar-factory"),
                        "-b", "0", "-r"], env=service_env, stdout=factory_log,
                        stderr=subprocess.STDOUT, start_new_session=True)
                    processes.append(factory)
                    services[1] = ("Calendar8", factory)
                    subprocess.run(["gdbus", "wait", "--session", "--timeout", "10",
                        "org.gnome.evolution.dataserver.Calendar8"], env=env, timeout=12, check=True)
                    records["checks"]["owned-factory-restarted"] = True
                    (restart_dir / "started").touch(mode=0o600)
                except Exception as error:
                    restart_failures.append(str(error))
                    (restart_dir / "failed").touch(mode=0o600)
            if not args.stock_backend:
                restart_thread = threading.Thread(target=factory_control, daemon=True)
                restart_thread.start()
            with fixture_module.CalDavFixture(directory) as peer:
                peer.receipt_path = directory / "synthetic-peer-receipt.json"
                env.update({"HSD_CALENDAR_TEST_URL": peer.url,
                            "HSD_CALENDAR_TEST_CERT": str(peer.cert),
                            "HSD_CALENDAR_PEER_RECEIPT": str(peer.receipt_path),
                            "HSD_CALDAV_TEST_URL": peer.url + peer.personal,
                            "HSD_CALDAV_TEST_CERT": str(peer.cert)})
                run = subprocess.run([str(executable)], env=env, capture_output=True, text=True, timeout=210)
                print(run.stdout, end="")
                print(run.stderr, end="")
                records["test_stdout"] = run.stdout
                records["test_stderr"] = run.stderr
                records["checks"]["test-exit"] = run.returncode == 0
                restart_stop.set()
                if restart_thread:
                    restart_thread.join(timeout=20)
                    if restart_thread.is_alive() or restart_failures:
                        raise RuntimeError("Private factory restart failed: " + str(restart_failures))
                for name, process in services:
                    mapped = sorted({line.split()[-1] for line in Path(f"/proc/{process.pid}/maps").read_text().splitlines()
                        if any(part in line for part in ("libedataserver-", "libedata-cal-", "libecalbackendcaldav", "hyprshelld-credentials"))})
                    records.setdefault("service_maps", {})[name] = mapped
                    if args.stock_backend:
                        records["checks"][f"{name}-stock-library"] = not any(str(build) in path for path in mapped) and any("libedataserver-" in path for path in mapped)
                    else:
                        records["checks"][f"{name}-private-library"] = any(str(build) in path and "libedataserver-" in path for path in mapped)
                    if name == "Calendar8":
                        records["checks"]["selected-caldav-backend"] = str(caldav_backend) in mapped
                        records["checks"]["selected-meta-backend"] = any("libedata-cal-" in path and ((str(build) not in path) == args.stock_backend) for path in mapped)
                    if name == "Sources5":
                        records["checks"]["private-credential-module"] = str(credentials / module.name) in mapped
                with peer.lock:
                    records["requests"] = list(peer.requests)
                if args.stock_backend:
                    records["checks"]["no-authenticated-peer-request"] = not any(row[2] for row in records["requests"])
                else:
                    records["checks"]["synthetic-peer-contacted"] = bool(records["requests"])
            result = 0 if all(records["checks"].values()) else 1
        finally:
            restart_stop.set()
            if restart_thread:
                restart_thread.join(timeout=20)
            for process in reversed(processes):
                stop(process)
            for name, log in logs:
                log.flush(); log.seek(0)
                text = log.read()
                records.setdefault("service_logs", {})[name] = text
                if text:
                    print(f"{name}: {text}")
                    result = 1
                log.close()
            if args.output:
                # Refuse to overwrite earlier failed or successful evidence.
                with args.output.open("x") as destination:
                    json.dump(records, destination, indent=2)
    return result


if __name__ == "__main__":
    raise SystemExit(main())
