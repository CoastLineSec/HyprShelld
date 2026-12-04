import argparse
from contextlib import contextmanager
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import time


def wait_until(condition, description):
    deadline = time.monotonic() + 5
    while time.monotonic() < deadline:
        if condition():
            return
        time.sleep(0.05)
    raise AssertionError(f"Timed out waiting for {description}")


def check_launcher_ipc(args, root):
    fixtures = Path(__file__).parent / "quickshell" / "launcher-ipc"
    bard = root / "bard" / "shell.qml"
    launcherd = root / "launcherd" / "shell.qml"
    for config, fixture, component in (
        (bard, "sender.qml", args.bard_source / "LauncherRequest.qml"),
        (launcherd, "receiver.qml", args.launcherd_source / "LauncherSurfaceRouter.qml"),
    ):
        config.parent.mkdir()
        shutil.copyfile(fixtures / fixture, config)
        shutil.copy(component, config.parent)

    runtime = root / "runtime"
    runtime.mkdir(mode=0o700)
    helper = root / "quickshell-helper"
    executable = args.quickshell.resolve()
    env = os.environ.copy()
    for name in ("DISPLAY", "WAYLAND_DISPLAY", "WAYLAND_SOCKET", "HYPRLAND_INSTANCE_SIGNATURE"):
        env.pop(name, None)
    env.update(
        QT_QPA_PLATFORM="offscreen",
        QT_QPA_PLATFORMTHEME="generic",
        QT_QPA_OFFSCREEN_NO_GLX="1",
        QT_QUICK_BACKEND="software",
        QS_DISABLE_CRASH_HANDLER="1",
        XDG_RUNTIME_DIR=str(runtime),
        XDG_CONFIG_HOME=str(root / "config"),
        XDG_STATE_HOME=str(root / "state"),
        XDG_CACHE_HOME=str(root / "cache"),
        XDG_DATA_HOME=str(root / "data"),
        HYPRSHELLD_QUICKSHELL_EXECUTABLE=str(helper),
    )
    command = [str(executable), "--no-color"]

    def ipc(config, *arguments):
        return subprocess.run(
            [*command, "ipc", "--path", str(config), *arguments],
            env=env, capture_output=True, text=True, timeout=3,
        )

    def call(config, function, *arguments):
        result = ipc(config, "call", "--", "test", function, *arguments)
        if result.returncode != 0:
            raise AssertionError(result.stdout + result.stderr)
        return result.stdout.strip()

    @contextmanager
    def launch(config):
        path = root / f"{config.parent.name}.log"
        with path.open("w") as log:
            process = subprocess.Popen(
                [*command, "--path", str(config)], env=env,
                stdout=log, stderr=subprocess.STDOUT,
            )
            try:
                wait_until(lambda: ipc(config, "show").returncode == 0, config.parent.name)
                yield
            except Exception:
                print(path.read_text(), flush=True)
                raise
            finally:
                process.terminate()
                try:
                    process.wait(timeout=2)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait()

    def wait_for_idle():
        wait_until(lambda: call(bard, "idle") == "true", "the bar request queue")

    def snapshot():
        return json.loads(call(launcherd, "snapshot"))

    with launch(bard):
        with launch(launcherd):
            # A missing executable must release the queue so later clicks can run.
            call(bard, "burst")
            wait_for_idle()
            assert snapshot() == []

            helper.symlink_to(executable)
            call(bard, "burst")
            wait_for_idle()
            received = snapshot()
            assert received == [
                ["DP-1", True, "DP-1"],
                ["DP-2", True, "DP-2"],
                ["DP-1", True, "DP-1"],
                ["DP-1", True, ""],
                ["-safe-output", True, "-safe-output"],
                ["missing", False, "-safe-output"],
            ], received

        # A stopped launcher remains stopped and a later receiver sees no backlog.
        call(bard, "burst")
        wait_for_idle()
        assert ipc(launcherd, "show").returncode != 0
        with launch(launcherd):
            assert snapshot() == []
            call(bard, "send", "DP-2")
            wait_for_idle()
            assert snapshot() == [["DP-2", True, "DP-2"]]


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--quickshell", type=Path, required=True)
    parser.add_argument("--bard-source", type=Path, required=True)
    parser.add_argument("--launcherd-source", type=Path, required=True)
    # A short runtime path leaves room for the Quickshell AF_UNIX socket names.
    with tempfile.TemporaryDirectory(prefix="hyprshelld-ipc-", dir="/tmp") as root:
        check_launcher_ipc(parser.parse_args(), Path(root))
