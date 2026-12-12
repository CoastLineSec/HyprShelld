# Qualifying the offline worker

Run the native checks in a disposable HyprShelld desktop. The test uses a real
bar widget to give a fixed offline calculation a lifetime. The package supplies
a plain text label. The trusted test controller supplies the executable and
the two numbers to add.

Build the two [qualification targets](../../tools/BUILDING.md#optional-worker-qualification).
Inside the guest, stage the binaries and controller as root from the build and
source trees. These commands assume the development preset.

```sh
install -d -m 0755 /usr/lib/hyprshelld/qualification
install -m 0755 build/dev/tests/worker-sandbox/hyprshelld-worker-{runner,calculation} /usr/lib/hyprshelld/qualification/
install -m 0644 tests/worker-sandbox/worker_controller.py /usr/lib/hyprshelld/qualification/
```

Continue as the guest desktop user. Create the [sample text widget](../../docs/components.md#try-a-text-widget)
with its manifest ID set to `org.example.worker-test`. Review it in Settings and
choose **Add to Bar**. To inspect its active instance UUID and installed package
digest, read the current plan inside the guest session.

```python
import json
import dbus

bus = dbus.SessionBus()
obj = bus.get_object("org.hyprshelld.Coordinator1", "/org/hyprshelld/Coordinator1/Components")
interface = "org.hyprshelld.ComponentRuntime1"
revision = dbus.Interface(obj, "org.freedesktop.DBus.Properties").Get(interface, "SurfacePlanRevision")
data, _ = dbus.Interface(obj, interface).GetSurfacePlan(revision, byte_arrays=True)
for instance, row in json.loads(bytes(data))["instances"].items():
    if row["componentId"] == "org.example.worker-test":
        print(instance, row["packageDigest"])
```

Pass those two values to the check as the shell variables `instance` and `digest`.

```sh
python3 tests/worker-sandbox/check_worker.py "$instance" "$digest"
```

The check verifies the sum, the private file and socket boundaries, rejection
of stale identities and malformed input, and recovery after a worker crash.
The controller binds each request to the published widget instance, package
digest and coordinator process. The calculation exchanges a single bounded
request and reply over private pipes. It has a 1 MiB scratch filesystem.
The runner requires cgroup v2 limits of at most 64 MiB of memory, zero swap,
12 tasks and a quarter of one CPU. It reads the kernel's effective settings
before starting the calculation. The user manager limits each job to 45 seconds.

Each lifecycle check waits for a separate action in the guest.

1. Run `check_worker.py` with the same arguments and `--await-stop disable`.
   When it prints `READY disable`, turn off the widget in **Settings → Components**.
   The check verifies that the worker and its child disappear and the bar and
   coordinator retain their process IDs.
2. Enable the widget again and verify its identity as above. Run the check
   with `--await-stop shell`. When it prints `READY shell`, stop
   `hyprshelld.service` in the guest user manager from another terminal.
   The check pauses the controller before the stop and verifies that the user
   manager removes the whole group while the controller is paused. A subsequent
   invocation fails while the shell is stopped.
