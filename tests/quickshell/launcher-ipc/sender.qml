//@ pragma ShellId launcher-ipc-sender

import Quickshell
import Quickshell.Io

ShellRoot {
    LauncherRequest { id: bridge }

    IpcHandler {
        target: "test"

        function burst(): void {
            bridge.toggle("DP-1");
            bridge.toggle("DP-2");
            bridge.toggle("DP-1");
            bridge.toggle("DP-1");
            bridge.toggle("-safe-output");
            bridge.toggle("missing");
        }

        function send(outputName: string): void {
            bridge.toggle(outputName);
        }

        function idle(): bool {
            return !bridge.requestInFlight && bridge.pendingOutputs.length === 0;
        }
    }
}
