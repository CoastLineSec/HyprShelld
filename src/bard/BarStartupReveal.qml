pragma ComponentBehavior: Bound

import QtQuick

// Keep the initial bar frame visible until login startup has either finished
// its advisory report or confirmed there is no startup context. The login
// supervisor stops waiting after ten seconds, so the reveal is also bounded.
Item {
    id: root

    required property var reporter
    property bool firstFramePresented: false
    property int minimumDuration: 250
    property int reportTimeout: 10000
    readonly property bool active: !firstFramePresented || !minimumElapsed || !reportResolved
    property bool minimumElapsed: false
    property bool reportResolved: false

    visible: false
    width: 0
    height: 0

    function resolveReport() {
        reportResolved = true;
        deadline.stop();
    }

    onFirstFramePresentedChanged: {
        if (firstFramePresented && !minimumElapsed)
            minimum.restart();
    }
    Component.onCompleted: {
        if (firstFramePresented && !minimumElapsed)
            minimum.restart();
        deadline.restart();
    }

    Timer {
        id: minimum
        interval: Math.max(0, root.minimumDuration)
        onTriggered: root.minimumElapsed = true
    }
    Timer {
        id: deadline
        interval: Math.max(0, root.reportTimeout)
        onTriggered: root.reportResolved = true
    }
    Connections {
        target: root.reporter
        function onContextChecked(available) {
            if (!available)
                root.resolveReport();
        }
        function onFinished(delivered) { root.resolveReport(); }
    }
}
