//@ pragma ShellId launcher-ipc-receiver

import Quickshell
import Quickshell.Io

ShellRoot {
    id: root

    property var requests: []

    LauncherSurfaceRouter {
        id: router

        availableOutputNames: ["DP-1", "DP-2", "-safe-output"]
        focusedOutputName: "DP-1"
    }

    IpcHandler {
        target: "launcher"

        function toggle(outputName: string): bool {
            const accepted = router.toggleOutput(outputName);
            root.requests.push([outputName, accepted, router.targetOutputName]);
            return accepted;
        }
    }

    IpcHandler {
        target: "test"

        function snapshot(): string {
            return JSON.stringify(root.requests);
        }
    }
}
