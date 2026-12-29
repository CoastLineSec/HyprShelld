#!/usr/bin/env python3
"""Exercise HyprShelld's user units in a disposable systemd VM.

The guest provides the generated product units and activation files, a private
user manager, and a fixture Hyprland session. Service processes may be replaced
with long-lived probes that own the original D-Bus names. Run as guest root,
with fixture UID/GID 1000 and its systemd runtime at /run/fixture-user. The
guest's graphical session fixture is test-hyprland-session.target. Its hyprctl
probe should accept a monitors query for the lifecycle instance.

Coordinator probes must send READY=1 once they own Coordinator1.
Pass --product-coordinator to test the real ControlComponent D-Bus API. The
Color1 probe must refuse startup while /run/fixture-user/deny-Color1 exists.
Pass --product-trayd with --product-coordinator to test the real tray daemon
using /fixture/dbus-probe TrayRenderer1 as the on-demand renderer.
"""

from contextlib import ExitStack, contextmanager
import os
from pathlib import Path
import select
import shlex
import socket
import subprocess
import sys
import time


COORDINATOR = "hyprshelld.service"
TARGET = "hyprshelld.target"
SURFACED = "hyprshelld-surfaced.service"
BARD = "hyprshelld-bard.service"
DOCK = "hyprshelld-dockd.service"
TRAY = "hyprshelld-trayd.service"
AUDIO = "hyprshelld-audiod.service"
LAUNCHERD = "hyprshelld-launcherd.service"
LOCK = "hyprshelld-lock.service"
ACCOUNTS = "hyprshelld-accountsd.service"
GRAPHICAL = "graphical-session.target"
SESSION = "test-hyprland-session.target"
COMPANIONS = ("hyprshelld-hyprpaper.service", "hyprshelld-hypridle.service")
BACKENDS = {
    "hyprshelld-configd.service": "Config1",
    "hyprshelld-componentd.service": "ComponentManager1",
    "hyprshelld-compositord.service": "Compositor1",
    "hyprshelld-searchd.service": "Search1",
    "hyprshelld-colord.service": "Color1",
    AUDIO: "Audio1",
}
CHILDREN = (SURFACED, BARD, LAUNCHERD, *BACKENDS, "hyprshelld-clockd.service", "hyprshelld-weatherd.service")
SHELL = (COORDINATOR, TARGET, *CHILDREN, *COMPANIONS, DOCK, TRAY)
RUNTIME = Path("/run/fixture-user")
DISPLAY = "wayland-8"
INSTANCE = "lifecycle"
USER = ("setpriv", "--reuid=1000", "--regid=1000", "--clear-groups")
USER_ENV = {
    "XDG_RUNTIME_DIR": str(RUNTIME),
    "DBUS_SESSION_BUS_ADDRESS": f"unix:path={RUNTIME}/bus",
    "HOME": "/home/fixture",
}


def run_as_user(*args, check=True, **environment):
    env = {**os.environ, **USER_ENV, **environment}
    return subprocess.run(
        (*USER, *args), check=check, capture_output=True, text=True,
        timeout=15, env=env,
    )


def ctl(*args, check=True):
    return run_as_user("systemctl", "--user", "--no-pager", *args, check=check)


def show(unit, property_name):
    return ctl("show", f"--property={property_name}", "--value", unit).stdout.strip()


def main_pid(unit):
    return int(show(unit, "MainPID"))


def inactive(*units):
    return all(show(unit, "ActiveState") in {"inactive", "failed"} for unit in units)


def wait_for(message, condition, timeout=10):
    deadline = time.monotonic() + timeout
    while not condition():
        if time.monotonic() >= deadline:
            raise AssertionError(message)
        time.sleep(0.1)


def check(message, condition):
    if not condition:
        raise AssertionError(message)


def announce(message):
    print(f"PASS {message}", flush=True)


def call_peer(name, check=True, **environment):
    object_path = f"/org/hyprshelld/{name}"
    return run_as_user(
        "busctl", "--user", "--timeout=4", "call", f"org.hyprshelld.{name}",
        object_path, "org.freedesktop.DBus.Peer", "Ping", check=check, **environment,
    )


def verify_coordinator_objects():
    for child, interface in (("Wallpaper", "org.hyprshelld.Wallpaper1"),
                             ("IdleLock", "org.hyprshelld.IdleLock1")):
        reply = run_as_user(
            "busctl", "--user", "--timeout=4", "call", "org.hyprshelld.Coordinator1",
            f"/org/hyprshelld/Coordinator1/{child}", "org.freedesktop.DBus.Introspectable",
            "Introspect",
        )
        check(f"Coordinator1 reached readiness without {interface}", interface in reply.stdout)


def activate(name, **environment):
    return run_as_user(
        "busctl", "--user", "--timeout=4", "call",
        "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
        "StartServiceByName", "su", f"org.hyprshelld.{name}", "0",
        check=False, **environment,
    )


def control_component(unit, action, check=True):
    return run_as_user(
        "busctl", "--user", "--timeout=4", "call", "org.hyprshelld.Coordinator1",
        "/org/hyprshelld/Coordinator1", "org.hyprshelld.Coordinator1",
        "ControlComponent", "ss", unit, action, check=check,
    )


def reported_state(unit):
    reply = run_as_user(
        "busctl", "--user", "--timeout=4", "get-property", "org.hyprshelld.Coordinator1",
        "/org/hyprshelld/Coordinator1", "org.hyprshelld.Coordinator1", "ComponentStates",
    )
    fields = shlex.split(reply.stdout)
    return fields[fields.index(unit) + 2] if unit in fields else None


def pids(units):
    # Read the whole group in one round trip, including during the 30 s burst test.
    values = ctl("show", "--property=Id,MainPID", *units).stdout.strip()
    blocks = [dict(line.split("=", 1) for line in block.splitlines()) for block in values.split("\n\n")]
    result = {props["Id"]: int(props["MainPID"]) for props in blocks}
    check("missing unit in PID snapshot", set(result) == set(units))
    return result


def wait_for_shell():
    wait_for(
        "the coordinator, target, shell surfaces, and all backends did not start",
        lambda: show(TARGET, "ActiveState") == "active"
        and show(AUDIO, "ActiveState") == "active"
        and all(pids((COORDINATOR, *CHILDREN)).values()),
    )
    call_peer("Coordinator1")
    call_peer("Color1")
    call_peer("Audio1")
    check("the tray started without active demand or after a manual stop", show(TRAY, "ActiveState") == "inactive")


def enable_companions():
    ctl("start", *COMPANIONS)
    wait_for("the enabled wallpaper and idle units did not start",
             lambda: all(pids(COMPANIONS).values()))


def stop_and_wait(*units):
    ctl("stop", *units)
    wait_for(f"units did not stop: {units}", lambda: inactive(*units))


def assert_stays_stopped(extra_units=()):
    end = time.monotonic() + 3
    while time.monotonic() < end:
        check(
            "shell services unexpectedly resurrected",
            inactive(COORDINATOR, TARGET, SURFACED, BARD, LAUNCHERD, DOCK, TRAY, *COMPANIONS, *extra_units),
        )
        time.sleep(0.15)


def assert_legacy_activation_denied():
    bus = subprocess.Popen(
        (*USER, "dbus-daemon", "--session", "--nofork", "--nopidfile", "--print-address=1"),
        stdout=subprocess.PIPE, text=True, env={**os.environ, **USER_ENV},
    )
    try:
        ready, _, _ = select.select([bus.stdout], [], [], 3)
        check("the D-Bus daemon did not announce its address", bool(ready))
        address = bus.stdout.readline().strip()
        check("the legacy test bus did not return a private address", address.startswith("unix:"))
        for name in (*BACKENDS.values(), "Tray1"):
            failed = activate(name, DBUS_SESSION_BUS_ADDRESS=address)
            check(f"{name} direct D-Bus activation unexpectedly succeeded", failed.returncode != 0)
            check(f"{name} still has a legacy D-Bus activation handler: {failed.stderr}",
                  "was not provided by any .service files" in failed.stderr)
    finally:
        bus.terminate()
        bus.wait(timeout=3)


@contextmanager
def verified_compositor():
    instance = RUNTIME / "hypr" / INSTANCE
    instance.mkdir(parents=True, exist_ok=True)
    compositor = subprocess.Popen(
        (*USER, "sleep", "infinity"), env={**os.environ, **USER_ENV},
    )
    try:
        with ExitStack() as stack:
            for socket_path in (RUNTIME / DISPLAY, instance / ".socket.sock"):
                listener = stack.enter_context(socket.socket(socket.AF_UNIX, socket.SOCK_STREAM))
                listener.bind(str(socket_path))
            (instance / "hyprland.lock").write_text(f"{compositor.pid}\n{DISPLAY}\n")
            yield
    finally:
        compositor.terminate()
        compositor.wait(timeout=3)


@contextmanager
def tray_renderer():
    process = subprocess.Popen(
        (*USER, "/fixture/dbus-probe", "TrayRenderer1"), env={**os.environ, **USER_ENV},
    )
    try:
        wait_for("the renderer did not start the tray",
                 lambda: show(COORDINATOR, "ActiveState") == "active"
                 and reported_state(TRAY) == "active" and main_pid(TRAY) > 0)
        call_peer("Tray1")
        yield
    finally:
        process.terminate()
        process.wait(timeout=3)


def exercise_tray_session():
    ctl("start", COORDINATOR)
    wait_for_shell()
    check("the coordinator allowed a tray start without a renderer",
          control_component(TRAY, "start", check=False).returncode != 0)
    peers = (COORDINATOR, *CHILDREN, LOCK, ACCOUNTS)

    def watcher_present():
        return run_as_user("busctl", "--user", "call", "org.freedesktop.DBus",
                           "/org/freedesktop/DBus", "org.freedesktop.DBus",
                           "NameHasOwner", "s", "org.kde.StatusNotifierWatcher").stdout.strip() == "b true"

    check("idle shell claimed the tray watcher", not watcher_present())
    crash_coordinator()
    wait_for("coordinator did not enter recovery", lambda: main_pid(COORDINATOR) == 0)
    with tray_renderer():
        wait_for("tray did not advertise a watcher", watcher_present)
        previous = pids(peers)
        announce("recovery picked up a new tray renderer")
        old_pid = main_pid(TRAY)
        ctl("kill", "--kill-whom=main", "--signal=SIGKILL", TRAY)
        wait_for("tray did not recover after SIGKILL",
                 lambda: main_pid(TRAY) not in {0, old_pid} and watcher_present())
        call_peer("Tray1")
        check("tray crash disturbed a peer", pids(peers) == previous)
    wait_for("tray remained active without a renderer",
             lambda: show(TRAY, "ActiveState") == "inactive" and not watcher_present())
    check("tray shutdown disturbed a peer", pids(peers) == previous)
    announce("tray demand, isolated crash recovery and host withdrawal")

    with tray_renderer():
        wait_for("tray did not return on new demand", watcher_present)
        control_component(TRAY, "stop")
        wait_for("manual tray stop failed", lambda: inactive(TRAY) and not watcher_present())
        verify_coordinator_recovery((*CHILDREN, LOCK, ACCOUNTS))
        time.sleep(0.6)
        check("recovery undid a manual tray stop", inactive(TRAY) and not watcher_present())
    announce("coordinator recovery preserves a manual tray stop")
    with tray_renderer():
        wait_for("fresh demand did not restore the tray", watcher_present)
        stop_and_wait(COORDINATOR)
        wait_for("shell stop left a tray watcher", lambda: inactive(*SHELL) and not watcher_present())
    announce("coordinator shutdown releases the tray even with a live renderer")


def exercise(product_coordinator, product_config, product_tray):
    ctl("start", "dbus.socket")
    ctl("start", TARGET, check=False)
    wait_for("shell started without a graphical session", lambda: inactive(*SHELL))
    announce("the target requires an active graphical session")

    ctl("start", SESSION)
    check("starting only the compositor session activated the shell", inactive(*SHELL))
    ctl("start", LOCK)
    call_peer("Accounts1")
    lock_pid = main_pid(LOCK)
    accounts_pid = main_pid(ACCOUNTS)
    check("the independent lock probe did not start", lock_pid > 0)
    check("the independent Accounts service did not activate", accounts_pid > 0)
    ctl("unset-environment", "WAYLAND_DISPLAY", "HYPRLAND_INSTANCE_SIGNATURE")
    ctl("start", COORDINATOR, check=False)
    wait_for("the unverified compositor activated the shell", lambda: inactive(*SHELL))
    ctl("reset-failed")
    ctl("set-environment", f"WAYLAND_DISPLAY={DISPLAY}", f"HYPRLAND_INSTANCE_SIGNATURE={INSTANCE}")
    with verified_compositor():
        if product_tray:
            exercise_tray_session()
        elif product_config:
            exercise_dock_session(lock_pid, accounts_pid)
        else:
            exercise_verified_session(lock_pid, accounts_pid, product_coordinator)


def crash_coordinator():
    ctl("kill", "--kill-whom=main", "--signal=SIGKILL", COORDINATOR)


def verify_coordinator_recovery(peers):
    previous = pids(peers)
    old_pid = main_pid(COORDINATOR)
    crash_coordinator()
    wait_for("the coordinator did not recover",
             lambda: main_pid(COORDINATOR) not in {0, old_pid} and show(COORDINATOR, "ActiveState") == "active")
    wait_for_shell()
    check("coordinator recovery disturbed peers", pids(peers) == previous)
    announce("the coordinator recovered with a new PID and preserved its peers")


def exhaust_coordinator_budget():
    ctl("reset-failed", COORDINATOR)
    for _ in range(5):
        verify_coordinator_recovery((*CHILDREN, *COMPANIONS, LOCK, ACCOUNTS))
    crash_coordinator()
    wait_for("the coordinator did not reach its restart limit",
             lambda: show(COORDINATOR, "Result") == "start-limit-hit")
    wait_for("restart exhaustion left shell children running", lambda: inactive(*SHELL))
    assert_stays_stopped(BACKENDS)
    announce("five starts in sixty seconds exhaust the budget and stop the shell group")


def exercise_verified_session(lock_pid, accounts_pid, product_coordinator):
    ctl("start", COORDINATOR)
    if product_coordinator:
        verify_coordinator_objects()
        announce("Wallpaper1 and IdleLock1 are available at Coordinator1 readiness")
    wait_for_shell()
    ctl("unset-environment", "WAYLAND_DISPLAY", "HYPRLAND_INSTANCE_SIGNATURE")
    ctl("start", *COMPANIONS)
    check("conditional companions started before the session environment was imported",
          inactive(*COMPANIONS))
    stop_and_wait(TARGET)
    wait_for("stopping the target did not stop the coordinator and its children",
             lambda: inactive(*SHELL))
    check("stopping the target affected the lock or Accounts",
          pids((LOCK, ACCOUNTS)) == {LOCK: lock_pid, ACCOUNTS: accounts_pid})
    announce("direct coordinator start, conditional companion gating, and explicit target stop")

    ctl("set-environment", f"WAYLAND_DISPLAY={DISPLAY}", f"HYPRLAND_INSTANCE_SIGNATURE={INSTANCE}")
    run_as_user(
        "/usr/bin/hyprshelld-session-start",
        WAYLAND_DISPLAY=DISPLAY, HYPRLAND_INSTANCE_SIGNATURE=INSTANCE,
    )
    wait_for_shell()
    enable_companions()
    previous = pids((COORDINATOR, *CHILDREN, *COMPANIONS, LOCK, ACCOUNTS))
    ctl("kill", "--kill-whom=main", "--signal=SIGKILL", SURFACED)
    call_peer("Config1")
    call_peer("Color1")
    call_peer("Audio1")
    wait_for("the crashed surface process did not restart",
             lambda: main_pid(SURFACED) not in {0, previous[SURFACED]})
    peers = tuple(unit for unit in previous if unit != SURFACED)
    check("a surface crash restarted or stopped a peer", pids(peers) == {
        unit: previous[unit] for unit in peers
    })
    call_peer("Coordinator1")
    announce("the session hook starts the shell and a crashed surface restarts without interrupting peers")

    qualify_component_isolation(BARD, product_coordinator)
    qualify_component_isolation(LAUNCHERD, product_coordinator)
    qualify_component_isolation(AUDIO, product_coordinator)

    configd = "hyprshelld-configd.service"
    if product_coordinator:
        control_component(configd, "stop")
        wait_for("coordinator did not report configd's manual stop",
                 lambda: reported_state(configd) == "inactive")
    else:
        stop_and_wait(configd)
    check("a client reactivated manually stopped configd",
          call_peer("Config1", check=False).returncode != 0)
    check("direct D-Bus activation reactivated manually stopped configd",
          activate("Config1").returncode != 0 and inactive(configd))
    check("stopping configd stopped the coordinator", main_pid(COORDINATOR) == previous[COORDINATOR])
    if product_coordinator:
        control_component(configd, "start")
        wait_for("coordinator did not report configd's explicit start",
                 lambda: reported_state(configd) == "active")
        qualify_failed_retry()
    else:
        ctl("start", configd)
    call_peer("Config1")
    announce("manual stop of a shell backend is respected while its coordinator remains running")

    verify_coordinator_recovery((*CHILDREN, *COMPANIONS, LOCK, ACCOUNTS))
    if product_coordinator:
        verify_coordinator_objects()
    exhaust_coordinator_budget()
    check("the restart limit affected the independent session, lock, or Accounts",
          show(GRAPHICAL, "ActiveState") == "active"
          and pids((LOCK, ACCOUNTS)) == {LOCK: lock_pid, ACCOUNTS: accounts_pid})
    ctl("reset-failed")

    check("D-Bus unexpectedly activated the coordinator", call_peer("Coordinator1", check=False).returncode != 0)
    ctl("start", SURFACED, BARD, LAUNCHERD, DOCK, TRAY, AUDIO, check=False)
    for name in (*BACKENDS.values(), "Tray1"):
        check(f"D-Bus unexpectedly activated the {name} backend",
              activate(name).returncode != 0 and call_peer(name, check=False).returncode != 0)
    assert_legacy_activation_denied()
    call_peer("Accounts1")
    assert_stays_stopped(BACKENDS)
    check("Accounts changed during denied shell activation", main_pid(ACCOUNTS) == accounts_pid)
    announce("starting UI services and activating shell D-Bus services are denied while independent Accounts still responds")

    ctl("start", TARGET)
    wait_for_shell()
    enable_companions()
    stopped = pids((COORDINATOR, SURFACED, AUDIO))
    ctl("stop", COORDINATOR)
    wait_for("intentional coordinator stop left shell children running", lambda: inactive(*SHELL))
    assert_stays_stopped(BACKENDS)
    ctl("restart", COORDINATOR)
    if product_coordinator:
        verify_coordinator_objects()
    wait_for_shell()
    enable_companions()
    check("restart after explicit stop reused a shell process",
          all(main_pid(unit) != pid for unit, pid in stopped.items()))
    announce("intentional coordinator stop ends the shell and explicit restart restores it")

    running = pids((COORDINATOR, *CHILDREN))
    ctl("restart", TARGET)
    wait_for_shell()
    check("explicit target restart retained a shell process",
          all(main_pid(unit) != pid for unit, pid in running.items()))
    announce("explicit target restart replaces the coordinator and its shell children")

    stop_and_wait(SESSION)
    wait_for("stopping the session left shell or lock units active",
             lambda: inactive(GRAPHICAL, LOCK, ACCOUNTS, *SHELL))
    announce("the graphical session owns Accounts, the lock, and the complete shell lifetime")


def set_dock_enabled(enabled):
    run_as_user("busctl", "--user", "call", "org.hyprshelld.Config1", "/org/hyprshelld/Config1",
                "org.hyprshelld.Config1", "SetDockEnabled", "b", str(enabled).lower())


def exercise_dock_session(lock_pid, accounts_pid):
    ctl("start", TARGET)
    wait_for_shell()
    check("the dock started with its default preference off", reported_state(DOCK) == "inactive")
    crash_coordinator()
    wait_for("coordinator did not enter recovery", lambda: main_pid(COORDINATOR) == 0)
    set_dock_enabled(True)
    wait_for("recovery missed a newly enabled dock", lambda: main_pid(DOCK) > 0)
    set_dock_enabled(False)
    wait_for("dock remained after withdrawal", lambda: reported_state(DOCK) == "inactive")
    announce("recovery picked up a newly enabled dock")
    qualify_dock_lifetime()

    verify_coordinator_recovery((*CHILDREN, DOCK, LOCK, ACCOUNTS))
    check("recovery affected independent services", pids((LOCK, ACCOUNTS)) == {LOCK: lock_pid, ACCOUNTS: accounts_pid})
    stop_and_wait(COORDINATOR)
    assert_stays_stopped(BACKENDS)
    announce("coordinator recovery preserves the dock and deliberate stop ends it")
    ctl("start", DOCK, check=False)
    assert_stays_stopped(BACKENDS)
    announce("direct dock start cannot revive a stopped shell")

    ctl("start", TARGET)
    wait_for_shell()
    wait_for("fresh shell did not restore the enabled dock", lambda: main_pid(DOCK) > 0)
    announce("a new shell restores the saved dock choice after deliberate stop")
    stop_and_wait(COORDINATOR)
    wait_for("explicit coordinator stop left its dock running", lambda: inactive(*SHELL))
    announce("an intentional coordinator stop releases the dock and the rest of the shell")


def qualify_dock_lifetime():
    check("the supervisor admitted a start with the dock disabled",
          control_component(DOCK, "start", check=False).returncode != 0)
    set_dock_enabled(True)
    wait_for("enabling the dock did not start it", lambda: reported_state(DOCK) == "active")
    qualify_component_isolation(DOCK, True)
    control_component(DOCK, "stop")
    wait_for("the dock did not stop", lambda: reported_state(DOCK) == "inactive")
    configd = "hyprshelld-configd.service"
    ctl("restart", configd)
    call_peer("Config1")
    set_dock_enabled(True)
    run_as_user("busctl", "--user", "call", "org.hyprshelld.Config1", "/org/hyprshelld/Config1",
                "org.hyprshelld.Config1", "SetBarHeight", "u", "48")
    time.sleep(0.6)
    check("Configd restart or unrelated config reactivated a manually stopped dock", inactive(DOCK))
    verify_coordinator_recovery((*CHILDREN, LOCK, ACCOUNTS))
    time.sleep(0.6)
    check("coordinator recovery undid a manual dock stop", inactive(DOCK))
    announce("coordinator recovery preserves a manual dock stop")
    control_component(DOCK, "start")
    wait_for("explicit dock restart failed", lambda: main_pid(DOCK) > 0)
    set_dock_enabled(False)
    wait_for("clearing the preference left the dock active", lambda: reported_state(DOCK) == "inactive")
    set_dock_enabled(True)
    wait_for("the dock did not return after a real preference transition", lambda: main_pid(DOCK) > 0)
    announce("dock opt-in and opt-out, retained manual stop, and explicit recovery through the coordinator")


def qualify_failed_retry():
    colors = "hyprshelld-colord.service"
    check("coordinator accepted control of an independent unit",
          control_component(ACCOUNTS, "stop", check=False).returncode != 0)
    check("coordinator accepted an unknown action",
          control_component(colors, "enable", check=False).returncode != 0)
    failed_restart_marker = RUNTIME / "deny-Color1"
    failed_restart_marker.touch()
    try:
        control_component(colors, "restart")
        wait_for("coordinator did not report colord exhausting its recovery budget",
                 lambda: reported_state(colors) == "failed", timeout=18)
        call_peer("Config1")
    finally:
        failed_restart_marker.unlink()
    control_component(colors, "restart")
    wait_for("the explicit coordinator retry did not reset the failed service",
             lambda: reported_state(colors) == "active" and main_pid(colors) > 0)
    call_peer("Color1")
    call_peer("Audio1")
    announce("the real coordinator reports a failed child and retries it after its systemd budget is exhausted")


def qualify_component_isolation(unit, product_coordinator):
    peers = [peer for peer in (COORDINATOR, *CHILDREN, *COMPANIONS, LOCK, ACCOUNTS)
             if peer != unit]
    previous = pids(peers)
    old_pid = main_pid(unit)
    ctl("kill", "--kill-whom=main", "--signal=SIGKILL", unit)
    wait_for(f"{unit} did not recover after SIGKILL",
             lambda: main_pid(unit) not in {0, old_pid} and show(unit, "ActiveState") == "active")
    if unit in BACKENDS:
        call_peer(BACKENDS[unit])
    check(f"{unit} crash disturbed a peer", pids(peers) == previous)

    if product_coordinator:
        control_component(unit, "stop")
        wait_for(f"coordinator did not report the explicit stop of {unit}",
                 lambda: reported_state(unit) == "inactive")
    else:
        stop_and_wait(unit)
    end = time.monotonic() + 3
    while time.monotonic() < end:
        check(f"{unit} restarted after an explicit stop", inactive(unit))
        time.sleep(0.15)
    if product_coordinator:
        control_component(unit, "start")
    else:
        ctl("start", unit)
    wait_for(f"{unit} did not start on request",
             lambda: main_pid(unit) > 0 and show(unit, "ActiveState") == "active")
    if unit in BACKENDS:
        call_peer(BACKENDS[unit])
    check(f"restarting {unit} disturbed a peer", pids(peers) == previous)
    # Keep these deliberate restarts out of the next shell lifetime test's start budget.
    ctl("reset-failed", unit)
    announce(f"{unit} crash, stop and start preserve all peer processes")


if __name__ == "__main__":
    if os.getuid() != 0 or not Path("/run/hsd-lifecycle-vm").is_file():
        sys.exit("This test requires the disposable HyprShelld lifecycle guest.")
    if sys.argv[1:] not in ([], ["--product-coordinator"], ["--product-coordinator", "--product-configd"],
                            ["--product-coordinator", "--product-trayd"]):
        sys.exit("Usage: session_lifecycle_vm_test.py [--product-coordinator [--product-configd | --product-trayd]]")
    try:
        exercise("--product-coordinator" in sys.argv, "--product-configd" in sys.argv,
                 "--product-trayd" in sys.argv)
    except (AssertionError, subprocess.SubprocessError) as error:
        print(f"FAIL {error}", file=sys.stderr, flush=True)
        if isinstance(error, subprocess.CalledProcessError):
            print(error.stderr, file=sys.stderr)
        for name in (*SHELL, SESSION, GRAPHICAL, LOCK, ACCOUNTS, "dbus.service"):
            result = ctl("show", "--property=Id,ActiveState,SubState,MainPID,Result", name, check=False)
            print(result.stdout or result.stderr, file=sys.stderr)
        raise
