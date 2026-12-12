pragma ComponentBehavior: Bound
import QtQuick

QtObject {
    id: root
    required property bool desktopVisible
    required property var provider
    property int batchDelay: 2500
    property int cooldownDelay: 60000
    property int displayDuration: 30000
    property bool actionPending: false
    property string actionError: ""
    readonly property Connections providerUpdates: Connections {
        target: root.provider
        ignoreUnknownSignals: true
        function onChanged() { root.finishAction(); }
    }
    property bool initialized: false
    Component.onCompleted: { initialized = true; reconcile(); }
    property var seen: ({})
    property var presented: []
    readonly property var waiting: provider?.snapshot?.pending ?? []
    readonly property bool canPresent: desktopVisible && !!provider && !provider.inhibited && !!provider.snapshot.enabled && !provider.snapshot.quiet
    function resolve(decision: string): void {
        if (presented.length !== 1 || !canPresent || actionPending || actionError || provider.busy
                || !["allow", "deny"].includes(decision)) return;
        lifetime.stop();
        actionPending = true;
        provider.decide(presented[0].key, decision);
        finishAction();
    }
    function finishAction(): void {
        if (!actionPending || provider.busy) return;
        actionPending = false;
        if (canPresent && presented.length && provider.error) {
            actionError = provider.error;
            lifetime.restart();
        } else {
            dismiss();
        }
    }
    function reconcile(): void {
        if (!initialized) return;
        const keys = waiting.map(row => row.key);
        if (!actionPending && !actionError) presented = presented.filter(row => keys.includes(row.key));
        if (!canPresent) {
            actionError = "";
            presented = [];
            return;
        }
        if (!presented.length && !cooldown.running && !batch.running
                && waiting.some(row => !seen[row.key])) batch.start();
    }
    function dismiss(): void {
        actionError = "";
        presented = [];
        cooldown.restart();
    }
    onWaitingChanged: reconcile()
    onCanPresentChanged: reconcile()
    readonly property Timer batchTimer: Timer {
        id: batch
        interval: root.batchDelay
        onTriggered: {
            if (!root.canPresent || cooldown.running || root.presented.length) return;
            const rows = root.waiting.filter(row => !root.seen[row.key]);
            for (const row of rows) root.seen[row.key] = true;
            root.presented = rows;
            if (rows.length) lifetime.restart();
        }
    }
    readonly property Timer cooldownTimer: Timer { id: cooldown; interval: root.cooldownDelay; onTriggered: root.reconcile() }
    readonly property Timer lifetimeTimer: Timer { id: lifetime; interval: root.displayDuration; onTriggered: root.dismiss() }

}
