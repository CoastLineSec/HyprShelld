pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import Quickshell.Io

Scope {
    id: root

    readonly property string executable:
        Quickshell.env("HYPRSHELLD_QUICKSHELL_EXECUTABLE") || "/usr/bin/quickshell"
    readonly property string launcherConfig:
        Quickshell.shellPath("../launcherd/shell.qml")
    property var pendingOutputs: []
    property bool requestInFlight: false

    function toggle(outputName: string): void {
        if (outputName.length === 0 || root.pendingOutputs.length >= 16)
            return;
        root.pendingOutputs = root.pendingOutputs.concat(outputName);
        root.sendNext();
    }

    function sendNext() {
        if (root.requestInFlight || root.pendingOutputs.length === 0)
            return;

        const outputName = root.pendingOutputs[0];
        root.pendingOutputs = root.pendingOutputs.slice(1);
        // Process.running changes later, after a burst can queue more clicks.
        root.requestInFlight = true;
        request.exec([
            root.executable, "ipc", "--path", root.launcherConfig,
            "call", "--", "launcher", "toggle", outputName
        ]);
    }

    Process {
        id: request
    }

    Connections {
        target: request

        function onExited(exitCode: int) {
            root.requestInFlight = false;
            // Drop this batch if the launcher disappears instead of replaying it
            // against a later launcher instance.
            if (exitCode !== 0) {
                root.pendingOutputs = [];
                return;
            }
            Qt.callLater(root.sendNext);
        }
    }

    Timer {
        running: root.requestInFlight
        interval: 2000
        onTriggered: {
            root.pendingOutputs = [];
            if (request.running)
                request.signal(9);
            else
                root.requestInFlight = false;
        }
    }
}
