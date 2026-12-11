pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

FocusScope {
    id: root

    property string selectedSourceId: "applications"
    property bool compact: false
    property bool interactive: true
    property bool animationsEnabled: true
    property int layoutDirection: Application.layoutDirection

    readonly property var sourceIds: [
        "applications",
        "files",
        "folders",
        "settings",
        "web"
    ]
    readonly property int selectedSourceIndex:
        root.sourceIndex(root.selectedSourceId)

    signal sourceRequested(string sourceId)

    function sourceIndex(sourceId) {
        switch (sourceId) {
        case "applications": return 0;
        case "files": return 1;
        case "folders": return 2;
        case "settings": return 3;
        case "web": return 4;
        default: return 0;
        }
    }

    function sourceId(sourceIndex) {
        return sourceIndex >= 0 && sourceIndex < root.sourceIds.length
            ? root.sourceIds[sourceIndex] : "";
    }

    function requestIndex(sourceIndex) {
        if (!root.interactive || sourceIndex < 0
                || sourceIndex >= sourceView.count) {
            return;
        }
        sourceView.currentIndex = sourceIndex;
        sourceView.positionViewAtIndex(sourceIndex, ListView.Contain);
        const nextSourceId = root.sourceId(sourceIndex);
        if (nextSourceId.length > 0)
            root.sourceRequested(nextSourceId);
    }

    function syncCurrentIndex() {
        sourceView.currentIndex = root.selectedSourceIndex;
        sourceView.positionViewAtIndex(
            root.selectedSourceIndex,
            ListView.Contain
        );
    }

    function focusSelected() {
        sourceView.forceActiveFocus(Qt.TabFocusReason);
        root.syncCurrentIndex();
    }

    objectName: "searchSourcePicker"
    implicitWidth: 620
    implicitHeight: 48
    enabled: interactive
    LayoutMirroring.enabled: layoutDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true
    Accessible.role: Accessible.PageTabList
    Accessible.name: qsTr("Search source")
    Accessible.description: qsTr(
        "Choose one source. The full launcher searches only the selected source."
    )

    onSelectedSourceIndexChanged: root.syncCurrentIndex()
    onCompactChanged: Qt.callLater(root.syncCurrentIndex)
    Component.onCompleted: root.syncCurrentIndex()

    ListView {
        id: sourceView

        objectName: "searchSourcePickerView"
        anchors.fill: parent
        orientation: ListView.Horizontal
        spacing: 6
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        flickableDirection: ListView.HorizontalFlick
        model: [
            {
                sourceId: "applications",
                label: qsTr("Applications"),
                symbol: "▦"
            },
            {
                sourceId: "files",
                label: qsTr("Files"),
                symbol: "▤"
            },
            {
                sourceId: "folders",
                label: qsTr("Folders"),
                symbol: "▰"
            },
            {
                sourceId: "settings",
                label: qsTr("Settings"),
                symbol: "⚙"
            },
            {
                sourceId: "web",
                label: qsTr("Web"),
                symbol: "◎"
            }
        ]
        currentIndex: root.selectedSourceIndex
        activeFocusOnTab: root.interactive
        keyNavigationEnabled: false
        highlightMoveDuration: root.animationsEnabled ? 110 : 0
        highlightResizeDuration: 0

        Keys.onPressed: event => {
            const rtl = root.layoutDirection === Qt.RightToLeft;
            let nextIndex = sourceView.currentIndex;
            if (event.key === Qt.Key_Left) {
                nextIndex += rtl ? 1 : -1;
            } else if (event.key === Qt.Key_Right) {
                nextIndex += rtl ? -1 : 1;
            } else if (event.key === Qt.Key_Home) {
                nextIndex = 0;
            } else if (event.key === Qt.Key_End) {
                nextIndex = sourceView.count - 1;
            } else if (event.key === Qt.Key_Return
                    || event.key === Qt.Key_Enter
                    || event.key === Qt.Key_Space) {
                root.requestIndex(sourceView.currentIndex);
                event.accepted = true;
                return;
            } else {
                return;
            }

            nextIndex = Math.max(
                0,
                Math.min(sourceView.count - 1, nextIndex)
            );
            if (nextIndex !== sourceView.currentIndex)
                root.requestIndex(nextIndex);
            event.accepted = true;
        }

        ScrollBar.horizontal: ScrollBar {
            policy: sourceView.contentWidth > sourceView.width
                ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
        }

        delegate: AbstractButton {
            font.family: ShellTheme.fontFamily
            id: sourceButton

            required property int index
            required property string sourceId
            required property string label
            required property string symbol

            objectName: "searchSource-" + sourceId
            width: root.compact && sourceView.width < 500
                ? Math.max(108, implicitWidth)
                : Math.max(
                    96,
                    (sourceView.width - sourceView.spacing * 4) / 5
                )
            height: 48
            leftPadding: root.compact ? 8 : 12
            rightPadding: root.compact ? 8 : 12
            spacing: 8
            checked: sourceId === root.selectedSourceId
            hoverEnabled: true
            focusPolicy: Qt.NoFocus

            Accessible.role: Accessible.PageTab
            Accessible.name: label
            Accessible.description: checked
                ? qsTr("Selected search source")
                : qsTr("Search only %1").arg(label)
            Accessible.checked: checked
            Accessible.onPressAction: sourceButton.clicked()

            onClicked: {
                sourceView.currentIndex = index;
                sourceView.positionViewAtIndex(index, ListView.Contain);
                root.sourceRequested(sourceId);
            }

            background: Rectangle {
                radius: ControlMetrics.radius(height)
                color: sourceButton.down
                    ? ShellTheme.surfacePressed
                    : sourceButton.checked
                        ? ShellTheme.primaryContainer
                        : sourceButton.hovered
                            ? ShellTheme.surfaceHover : ShellTheme.card
                border.width: sourceButton.checked || (ControlMetrics.precise && sourceButton.hovered) ? 1 : 0
                border.color: ShellTheme.primary

                Behavior on color {
                    enabled: root.animationsEnabled

                    ColorAnimation {
                        duration: ShellTheme.transitionDuration
                        easing.type: Easing.OutCubic
                    }
                }
            }

            contentItem: Row {
                spacing: root.compact ? 0 : sourceButton.spacing

                Text {
                    font.family: ShellTheme.fontFamily
                    anchors.verticalCenter: parent.verticalCenter
                    visible: !root.compact
                    text: sourceButton.symbol
                    color: sourceButton.checked
                        ? ShellTheme.primaryContainerForeground
                        : ShellTheme.onSurfaceMuted
                    font.pixelSize: 17
                    textFormat: Text.PlainText
                    Accessible.ignored: true
                }

                Text {
                    font.family: ShellTheme.fontFamily
                    objectName: sourceButton.objectName + "-label"
                    anchors.verticalCenter: parent.verticalCenter
                    text: sourceButton.label
                    color: sourceButton.checked
                        ? ShellTheme.primaryContainerForeground
                        : ShellTheme.onSurface
                    font.pixelSize: 13
                    font.weight: sourceButton.checked
                        ? Font.DemiBold : Font.Medium
                    elide: Text.ElideRight
                    maximumLineCount: 1
                    textFormat: Text.PlainText
                }
            }
        }
    }
}
