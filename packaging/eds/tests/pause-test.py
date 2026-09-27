"""Actual EDS pause/retention regression, synthetic peer and private bus only.

Never deletes EDS sources successfully or opens its SQLite files. Existing
lifecycle-* and transport evidence is preserved. No host activation directories
are added to the bus. Result flags describe observed outcomes, not upload receipts.
"""

import argparse
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import queue
import signal
import socket
import subprocess
import tempfile
import threading
import time
import uuid

BASE = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location(
    "synthetic_caldav", BASE / "calendar_caldav_fixture.py")
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)
SOURCE = "hsd-private-pause-probe"


class PausePeer(module.CalDavFixture):
    def __init__(self, directory):
        super().__init__(directory)
        self.held = threading.Event()
        self.release = threading.Event()
        self.hold_next_put = False
        self.drop_held_reply = False
        self.held_timeout = False
        original = self.server.RequestHandlerClass
        peer = self

        class Handler(original):
            def reply(self, status, body=b"", kind="text/plain", headers=None):
                # Original fixture commits PUT before calling reply. At this gate
                # the peer accepted intent but EDS has not received its response.
                should_hold = False
                with peer.lock:
                    if self.command == "PUT" and status in (201, 204) and peer.hold_next_put:
                        peer.hold_next_put = False
                        should_hold = True
                if should_hold:
                    peer.held.set()
                    if not peer.release.wait(15):
                        peer.held_timeout = True
                    if peer.drop_held_reply:
                        self.close_connection = True
                        try:
                            self.connection.shutdown(socket.SHUT_RDWR)
                        except OSError:
                            pass
                        self.connection.close()
                        return
                try:
                    super().reply(status, body, kind, headers)
                except (BrokenPipeError, ConnectionResetError):
                    # Deliberate dropped-response tests may close a keepalive.
                    self.close_connection = True
        self.server.RequestHandlerClass = Handler

    def arm(self, drop=False):
        self.held.clear()
        self.release.clear()
        self.drop_held_reply = drop
        self.hold_next_put = True

    def snapshot(self):
        with self.lock:
            return list(self.requests), dict(self.objects)

    def __exit__(self, *args):
        self.release.set()
        super().__exit__(*args)


def stop(process):
    if process.poll() is None:
        os.killpg(process.pid, signal.SIGTERM)
        try:
            process.wait(timeout=4)
        except subprocess.TimeoutExpired:
            os.killpg(process.pid, signal.SIGKILL)
            process.wait(timeout=4)


def private_bus_address(process, timeout=10):
    """Bound startup even when a child writes a partial/no address line."""
    lines = queue.Queue()
    threading.Thread(target=lambda: lines.put(process.stdout.readline()), daemon=True).start()
    try:
        address = lines.get(timeout=timeout).strip()
    except queue.Empty as error:
        raise TimeoutError("private bus address deadline") from error
    if not address.startswith("unix:"):
        raise RuntimeError("private bus failed before any EDS action")
    return address


class Probe:
    def __init__(self, fixture, env, existing, token, logs, processes, transcript, method="HyprShelld", probe_path=None):
        log = tempfile.TemporaryFile(mode="w+")
        logs.append((f"probe-{len(logs)}", log))
        self.process = subprocess.Popen([str(probe_path or BASE / "pause-probe"), fixture.url + fixture.personal,
                                         str(fixture.cert), "existing" if existing else "new", token, method],
            env=env, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=log,
            text=True, start_new_session=True)
        processes.append(self.process)
        self.lines = queue.Queue()
        self.pending = []
        self.transcript = transcript
        def reader():
            for line in self.process.stdout:
                self.lines.put(line.rstrip())
            self.lines.put("__EOF__")
        threading.Thread(target=reader, daemon=True).start()
        self.receive("ready", 25)

    def receive(self, phase, timeout=15):
        deadline = time.monotonic() + timeout
        for index, line in enumerate(self.pending):
            if line.startswith(phase + "|"):
                return self.pending.pop(index).split("|", 2)
        while time.monotonic() < deadline:
            line = self.lines.get(timeout=deadline - time.monotonic())
            if line == "__EOF__":
                raise RuntimeError(f"probe exited awaiting {phase}: {self.process.poll()}")
            self.transcript.append(line)
            if not line.startswith("cap "):
                print(line, flush=True)
            if line.startswith(phase + "|"):
                return line.split("|", 2)
            self.pending.append(line)
        raise TimeoutError(f"probe phase {phase}")

    def command(self, value, timeout=15):
        self.process.stdin.write(value + "\n")
        self.process.stdin.flush()
        return self.receive(value, timeout)

    def close(self):
        self.process.stdin.write("quit\n")
        self.process.stdin.flush()
        self.process.wait(timeout=12)
        if self.process.returncode != 0:
            raise RuntimeError("probe shutdown failed")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--label", required=True)
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("--probe", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--registry-modules", type=Path)
    parser.add_argument("--registry")
    parser.add_argument("--factory")
    args = parser.parse_args()
    if not args.label.replace("-", "").isalnum():
        raise ValueError("Invalid evidence label")
    if args.registry_modules and (not args.registry_modules.is_dir() or
                                 not args.registry_modules.resolve().is_relative_to(args.build.resolve())):
        raise ValueError("Registry modules must be a directory inside the private build")
    args.output.mkdir(parents=True, exist_ok=True)
    destination = args.output / f"pause-{args.label}-results.json"
    if destination.exists():
        raise FileExistsError("Preserve prior evidence; use a new --label")
    result = {"checks": [], "probe": [], "authentication_method": "HyprShelld",
              "build": str(args.build.resolve()), "label": args.label,
              "registry_modules": str(args.registry_modules.resolve()) if args.registry_modules else "empty",
              "sanitizer_options": {key: os.environ[key] for key in ("ASAN_OPTIONS", "UBSAN_OPTIONS") if key in os.environ}}
    processes = []
    logs = []
    failed = False

    def check(name, value, detail=None):
        result["checks"].append({"name": name, "passed": bool(value), "detail": detail})
        print(f"CHECK {name}: {bool(value)}", flush=True)

    def eventually(predicate, timeout=10):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            if predicate():
                return True
            time.sleep(0.05)
        return False

    try:
        with tempfile.TemporaryDirectory(prefix="hsd-eds-pause-") as directory:
            root = Path(directory)
            paths = {name: root / name for name in ("home", "config", "data", "cache", "state", "runtime")}
            for path in paths.values():
                path.mkdir(mode=0o700)
            providers = root / "empty-camel-providers"
            providers.mkdir(mode=0o700)
            native = args.build.resolve() / "src"
            libpaths = [native / path for path in ("libedataserver", "camel", "libebackend",
                "calendar/libecal", "calendar/libedata-cal", "private")]
            env = {"PATH": "/usr/bin:/bin", "LANG": "C.UTF-8", "HOME": str(paths["home"]),
                   "XDG_CONFIG_HOME": str(paths["config"]), "XDG_DATA_HOME": str(paths["data"]),
                   "XDG_CACHE_HOME": str(paths["cache"]), "XDG_STATE_HOME": str(paths["state"]),
                   "XDG_RUNTIME_DIR": str(paths["runtime"]), "XDG_CONFIG_DIRS": str(paths["config"]),
                   "XDG_DATA_DIRS": "/usr/share", "GSETTINGS_BACKEND": "memory", "GIO_USE_VFS": "local",
                   "TZ": "UTC", "DBUS_SYSTEM_BUS_ADDRESS": "unix:path=/nonexistent-hsd-system-bus",
                   "LD_LIBRARY_PATH": ":".join(map(str, libpaths)), "EDS_CAMEL_PROVIDER_DIR": str(providers),
                   "EDS_CALENDAR_MODULES": str(native / "calendar/backends/caldav"),
                   "EDS_REGISTRY_MODULES": str(args.registry_modules.resolve() if args.registry_modules else providers),
                   "EDS_TESTING": "1", "G_DEBUG": "fatal-warnings"}
            env.update(result["sanitizer_options"])
            result["ldd"] = subprocess.run(["ldd", str(args.probe.resolve())], env=env,
                check=True, capture_output=True, text=True).stdout
            result["hashes"] = {}
            for path in [BASE / "pause-probe.cpp", args.probe.resolve(), BASE / "pause-test.py",
                         native / "calendar/backends/caldav/libecalbackendcaldav.so",
                         Path(args.registry or native / "services/evolution-source-registry/evolution-source-registry"),
                         Path(args.factory or native / "services/evolution-calendar-factory/evolution-calendar-factory")]:
                result["hashes"][str(path)] = hashlib.sha256(path.read_bytes()).hexdigest()
            for libdir in libpaths:
                for path in sorted(libdir.glob("*.so.*.*")):
                    if path.is_file():
                        result["hashes"][str(path.resolve())] = hashlib.sha256(path.read_bytes()).hexdigest()
            if args.registry_modules:
                for path in sorted(args.registry_modules.glob("*.so")):
                    result["hashes"][str(path.resolve())] = hashlib.sha256(path.read_bytes()).hexdigest()
            bus_config = root / "bus.conf"
            bus_config.write_text('<busconfig><type>session</type><listen>unix:tmpdir=/tmp</listen>'
                '<auth>EXTERNAL</auth><policy context="default"><allow send_destination="*"/>'
                '<allow receive_sender="*"/><allow own="*"/></policy></busconfig>')
            bus = subprocess.Popen(["dbus-daemon", "--nofork", "--print-address=1", f"--config-file={bus_config}"],
                env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, start_new_session=True)
            processes.append(bus)
            address = private_bus_address(bus)
            env["DBUS_SESSION_BUS_ADDRESS"] = address
            services = []

            def start_services():
                registry_binary = args.registry or str(native / "services/evolution-source-registry/evolution-source-registry")
                factory_binary = args.factory or str(native / "services/evolution-calendar-factory/evolution-calendar-factory")
                for executable, name, flags in ((registry_binary, "Sources5", []),
                                               (factory_binary, "Calendar8", ["-b", "0", "-r"])):
                    log = tempfile.TemporaryFile(mode="w+")
                    logs.append((f"{name}-{len(logs)}", log))
                    service = subprocess.Popen([executable, *flags], env=env, stdout=log,
                        stderr=subprocess.STDOUT, start_new_session=True)
                    processes.append(service)
                    services.append(service)
                    subprocess.run(["gdbus", "wait", "--session", "--timeout", "10",
                        f"org.gnome.evolution.dataserver.{name}"], env=env, timeout=12, check=True)

            def maps():
                for index, service in enumerate(services):
                    rows = Path(f"/proc/{service.pid}/maps").read_text().splitlines()
                    selected = sorted(set(row.split()[-1] for row in rows if any(term in row for term in
                        ("libedataserver-", "libedata-cal-", "libebackend-", "libecalbackendcaldav", "module-cache-reaper"))))
                    result.setdefault("process_maps", {})[str(service.pid)] = selected
                    expected = ["libedataserver-", "libebackend-"]
                    if index == 1:
                        expected.extend(["libedata-cal-", "libecalbackendcaldav"])
                    elif args.registry_modules:
                        expected.append("module-cache-reaper")
                    check(f"private-backend-selection-{service.pid}", all(any(
                        term in row and str(args.build.resolve()) in row for row in selected)
                        for term in expected), selected)

            start_services()
            with PausePeer(root) as fixture:
                active1 = "active:" + str(uuid.uuid4())
                probe = Probe(fixture, env, False, active1, logs, processes, result["probe"], probe_path=args.probe.resolve())
                def has_cap(index, key):
                    return probe.command(f"cap {index} {key}")[1] == "yes"
                def acknowledgement(token):
                    prefix, value = token.split(":", 1)
                    capability = f"hsd-{prefix}-{value}"
                    return all(has_cap(index, capability) for index in (0, 1))
                def ack(token):
                    okay = eventually(lambda: acknowledgement(token), 12)
                    check("matching-backend-ack-" + token, okay)
                    if not okay:
                        raise RuntimeError("backend never acknowledged current policy")
                def success(command):
                    response = probe.command(command)
                    check(command, response[1] == "ok", response)
                    return response
                def offline_refresh(index):
                    response = probe.command(f"refresh {index}")
                    check(f"paused-refresh-{index}-reports-offline", response[1:] == ["failed", "e-client-error-quark:6"], response)
                def read(index, uid, title):
                    response = probe.command(f"read {index} {uid}")
                    check(f"read-{index}-{uid}-{title}", response[1:] == ["ok", title], response)
                def objects_have(uid, title=None):
                    _, objects = fixture.snapshot()
                    return any((f"UID:{uid}\r\n".encode() in body and
                                (title is None or f"SUMMARY:{title}\r\n".encode() in body))
                               for body in objects.values())
                def no_requests(label, before):
                    # A negative post-ack observation window supplements explicit
                    # commands. It is not used to manufacture acknowledgement.
                    time.sleep(0.25)
                    after, _ = fixture.snapshot()
                    check(label, len(after) == before, after[before:])

                for index in (0, 1):
                    check(f"policy-capability-client-{index}", has_cap(index, "hsd-calendar-policy-v1"))
                ack(active1)
                check("initial-seed-download", eventually(lambda:
                    probe.command("read 0 fixture-event")[1] == "ok"))
                maps()
                success("create 1 delete-after-pause RemoteDeleteCandidate")
                check("remote-delete-candidate-exists", objects_have("delete-after-pause"))
                fixture.arm()
                check("inflight-started", probe.command("begin-create 0 inflight-held AcceptedBeforePause")[1] == "started")
                check("peer-accepted-held-write", fixture.held.wait(5))
                paused1 = "paused:" + str(uuid.uuid4())
                success("deny-lookup")
                success("state " + paused1)
                early = False
                until = time.monotonic() + 0.5
                while time.monotonic() < until:
                    early |= any(has_cap(index, "hsd-paused-" + paused1.split(":")[1]) for index in (0, 1))
                    time.sleep(0.05)
                check("no-pause-ack-before-issued-write-drains", not early)
                fixture.release.set()
                completed = probe.receive("write-finished inflight-held", 10)
                result["held_write_outcome"] = completed
                success("join")
                ack(paused1)
                before = len(fixture.snapshot()[0])
                for index in (0, 1):
                    offline_refresh(index)
                success("create 0 offline-created OfflineCreated")
                success("modify 1 fixture-event OfflineModified")
                success("delete 0 delete-after-pause")
                read(1, "offline-created", "OfflineCreated")
                read(0, "fixture-event", "OfflineModified")
                result["offline_delete_direct_lookup"] = probe.command("read 1 delete-after-pause")
                check("offline-delete-hidden-from-query", probe.command("query 1 delete-after-pause")[1] == "absent")
                success("auth " + active1)
                no_requests("zero-remote-requests-after-pause-ack", before)
                check("offline-create-not-at-peer", not objects_have("offline-created"))
                check("offline-modify-not-at-peer", objects_have("fixture-event", "Shared planning"))
                check("offline-delete-intent-not-yet-at-peer", objects_have("delete-after-pause"))
                removal = probe.command("remove-source")
                check("managed-source-removal-refused", removal[1] == "failed", removal)
                success("disable")
                result["cache_before_restart"] = sorted(str(path.relative_to(root)) for path in paths["cache"].rglob("*")
                                                        if path.is_file())
                probe.close()
                for service in reversed(services): stop(service)
                services.clear()
                before = len(fixture.snapshot()[0])
                start_services()
                probe = Probe(fixture, env, True, paused1, logs, processes, result["probe"], probe_path=args.probe.resolve())
                ack(paused1)
                read(0, "offline-created", "OfflineCreated")
                read(1, "fixture-event", "OfflineModified")
                result["offline_delete_restarted_direct_lookup"] = probe.command("read 0 delete-after-pause")
                check("offline-delete-survives-restart", probe.command("query 0 delete-after-pause")[1] == "absent")
                success("create 1 offline-after-restart RestartCreated")
                offline_refresh(0)
                no_requests("restart-parked-without-credentials-no-network", before)
                maps()
                result["cache_after_restart"] = sorted(str(path.relative_to(root)) for path in paths["cache"].rglob("*")
                                                       if path.is_file())
                check("parked-cache-remains-canonical", (paths["cache"] / "evolution/calendar" / SOURCE / "cache.db").is_file())
                check("no-parked-cache-in-trash", not (paths["cache"] / "evolution/calendar/trash" / SOURCE).exists())
                check("parked-source-retained", any(paths["config"].rglob(SOURCE + ".source")))
                active2 = "active:" + str(uuid.uuid4())
                success("state " + active2)
                ack(active2)
                before = len(fixture.snapshot()[0])
                success("auth " + active1)
                success("auth missing")
                success("refresh 1")
                no_requests("resume-rejects-old-or-missing-credential-token", before)
                success("auth " + active2)
                success("refresh 0")
                check("resume-uploads-offline-create", eventually(lambda: objects_have("offline-created", "OfflineCreated")))
                check("resume-uploads-offline-modification", eventually(lambda: objects_have("fixture-event", "OfflineModified")))
                check("resume-delivers-offline-delete", eventually(lambda: not objects_have("delete-after-pause")))
                check("resume-uploads-restart-create", eventually(lambda: objects_have("offline-after-restart", "RestartCreated")))

                # A changed source URI or method invalidates the admitted tuple.
                # Restoring its old bytes must not resurrect old credentials.
                for field, changed, restored in (("uri", fixture.url + fixture.readonly, fixture.url + fixture.personal),
                                                  ("method", "password", "HyprShelld")):
                    before_mutation = len(fixture.snapshot()[0])
                    success(field + " " + changed)
                    old_cap = "hsd-active-" + active2.split(":")[1]
                    check(field + "-drift-retires-active-admission", eventually(lambda:
                        all(not has_cap(index, old_cap) for index in (0, 1))))
                    retired_requests = fixture.snapshot()[0]
                    draining = retired_requests[before_mutation:]
                    result.setdefault("drift_retirement_requests", {})[field] = draining
                    if field == "uri":
                        # An already-issued request to the original endpoint may
                        # drain before retirement. The changed endpoint must never
                        # receive a request, including during that transition.
                        check("uri-drift-never-requests-changed-endpoint", not any(
                            path.startswith(fixture.readonly) for _, path, _ in draining), draining)
                    # Capability retirement is the phase boundary. Neither stale
                    # auth nor restoring the old bytes may start another request.
                    before = len(retired_requests)
                    success("auth " + active2)
                    offline_refresh(0)
                    no_requests(field + "-drift-no-network-with-old-token", before)
                    success(field + " " + restored)
                    success("auth " + active2)
                    offline_refresh(1)
                    no_requests(field + "-restored-bytes-do-not-revive-old-token", before)
                    active2 = "active:" + str(uuid.uuid4())
                    success("state " + active2)
                    ack(active2)
                    success("auth " + active2)
                    success("refresh 0")
                    success(f"create 1 {field}-restored RestoredAdmission")
                    check(field + "-fresh-token-restores-upload", eventually(lambda:
                        objects_have(field + "-restored", "RestoredAdmission")))

                # The server accepts a write then drops its reply. Pause must still
                # complete without claiming remote rollback or erasing cached work.
                fixture.arm(drop=True)
                probe.command("begin-create 1 ambiguous-held PeerAcceptedReplyLost")
                check("ambiguous-peer-received-write", fixture.held.wait(5))
                paused2 = "paused:" + str(uuid.uuid4())
                success("state " + paused2)
                check("ambiguous-no-early-ack", not any(has_cap(index,
                    "hsd-paused-" + paused2.split(":")[1]) for index in (0, 1)))
                fixture.release.set()
                result["ambiguous_write_outcome"] = probe.receive("write-finished ambiguous-held", 12)
                success("join")
                ack(paused2)
                check("ambiguous-peer-accepted-is-explicit", objects_have("ambiguous-held", "PeerAcceptedReplyLost"))
                result["ambiguous_local_read"] = probe.command("read 0 ambiguous-held")
                before = len(fixture.snapshot()[0])
                offline_refresh(0)
                success("auth " + active2)
                no_requests("ambiguous-path-paused-no-further-requests", before)
                # A managed live backend must not become ordinary password-mode
                # merely because a caller changes mutable source metadata.
                active3 = "active:" + str(uuid.uuid4())
                success("method password")
                success("state " + active3)
                success("auth " + active3)
                offline_refresh(1)
                no_requests("managed-method-drift-cannot-reenable-network", before)
                check("peer-gate-not-timed-out", not fixture.held_timeout)
                result["peer_requests"] = fixture.snapshot()[0]
                probe.close()
    except Exception as error:
        failed = True
        result["exception"] = f"{type(error).__name__}: {error}"
        print(result["exception"], flush=True)
    finally:
        result["unexpected_process_exits"] = [process.returncode for process in processes
                                              if process.poll() is not None and process.returncode != 0]
        for process in reversed(processes): stop(process)
        result["processes_retired"] = all(process.poll() is not None for process in processes)
        result["logs_clean"] = True
        for name, log in logs:
            log.flush(); log.seek(0)
            content = log.read()
            result["logs_clean"] &= not bool(content)
            (args.output / f"pause-{args.label}-{name}.log").write_text(content)
            log.close()
        result["passed"] = (not failed and all(row["passed"] for row in result["checks"])
                            and result["logs_clean"] and result["processes_retired"]
                            and not result["unexpected_process_exits"])
        destination.write_text(json.dumps(result, indent=2) + "\n")
    print(json.dumps({"passed": result["passed"], "checks": len(result["checks"]),
                      "result": str(destination)}, indent=2))
    return 0 if result["passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
