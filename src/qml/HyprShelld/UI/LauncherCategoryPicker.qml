pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

FocusScope {
    id: root

    required property var categoryModel
    property string selectedCategoryId: "all"
    property bool compact: false
    property bool interactive: true
    property bool animationsEnabled: true
    property int layoutDirection: Application.layoutDirection

    readonly property color selectedForeground:
        ShellTheme.primaryContainerForeground

    signal categoryRequested(string categoryId)

    function categoryIndex(categoryId) {
        switch (categoryId) {
        case "all": return 0;
        case "favorites": return 1;
        case "development": return 2;
        case "internet": return 3;
        case "office": return 4;
        case "graphics": return 5;
        case "audio-video": return 6;
        case "games": return 7;
        case "system": return 8;
        case "utilities": return 9;
        case "other": return 10;
        default: return 0;
        }
    }

    function categoryId(modelIndex) {
        switch (modelIndex) {
        case 0: return "all";
        case 1: return "favorites";
        case 2: return "development";
        case 3: return "internet";
        case 4: return "office";
        case 5: return "graphics";
        case 6: return "audio-video";
        case 7: return "games";
        case 8: return "system";
        case 9: return "utilities";
        case 10: return "other";
        default: return "";
        }
    }

    function requestIndex(modelIndex) {
        if (modelIndex < 0 || modelIndex >= categoryView.count)
            return;
        categoryView.currentIndex = modelIndex;
        categoryView.positionViewAtIndex(modelIndex, ListView.Contain);
        const nextCategoryId = root.categoryId(modelIndex);
        if (nextCategoryId.length > 0)
            root.categoryRequested(nextCategoryId);
    }

    function focusSelected() {
        categoryView.forceActiveFocus(Qt.TabFocusReason);
        root.syncCurrentIndex();
    }

    function syncCurrentIndex() {
        if (categoryView.count === 0) {
            categoryView.currentIndex = -1;
            return;
        }
        const selectedIndex = Math.min(
            categoryView.count - 1,
            root.categoryIndex(root.selectedCategoryId)
        );
        categoryView.currentIndex = selectedIndex;
        categoryView.positionViewAtIndex(selectedIndex, ListView.Contain);
    }

    objectName: "launcherCategoryPicker"
    implicitWidth: compact ? 360 : 176
    implicitHeight: compact ? 48 : 420
    enabled: interactive
    LayoutMirroring.enabled: layoutDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true
    Accessible.role: Accessible.PageTabList
    Accessible.name: qsTr("Application categories")

    onSelectedCategoryIdChanged: root.syncCurrentIndex()
    onCategoryModelChanged: Qt.callLater(root.syncCurrentIndex)
    onCompactChanged: Qt.callLater(root.syncCurrentIndex)
    Component.onCompleted: root.syncCurrentIndex()

    ListView {
        id: categoryView

        anchors.fill: parent
        orientation: root.compact
            ? ListView.Horizontal : ListView.Vertical
        spacing: 6
        clip: true
        model: root.categoryModel
        boundsBehavior: Flickable.StopAtBounds
        flickableDirection: root.compact
            ? Flickable.HorizontalFlick : Flickable.VerticalFlick
        highlightMoveDuration: root.animationsEnabled ? 120 : 0
        highlightResizeDuration: 0
        activeFocusOnTab: root.interactive
        keyNavigationEnabled: false
        currentIndex: count > 0 ? 0 : -1

        onCountChanged: Qt.callLater(root.syncCurrentIndex)

        Keys.onPressed: event => {
            const rtl = root.layoutDirection === Qt.RightToLeft;
            let nextIndex = categoryView.currentIndex;
            if (root.compact && event.key === Qt.Key_Left) {
                nextIndex += rtl ? 1 : -1;
            } else if (root.compact && event.key === Qt.Key_Right) {
                nextIndex += rtl ? -1 : 1;
            } else if (!root.compact && event.key === Qt.Key_Up) {
                --nextIndex;
            } else if (!root.compact && event.key === Qt.Key_Down) {
                ++nextIndex;
            } else if (event.key === Qt.Key_Home) {
                nextIndex = 0;
            } else if (event.key === Qt.Key_End) {
                nextIndex = categoryView.count - 1;
            } else if (event.key === Qt.Key_Return
                    || event.key === Qt.Key_Enter
                    || event.key === Qt.Key_Space) {
                root.requestIndex(categoryView.currentIndex);
                event.accepted = true;
                return;
            } else {
                return;
            }

            nextIndex = Math.max(
                0,
                Math.min(categoryView.count - 1, nextIndex)
            );
            if (nextIndex !== categoryView.currentIndex)
                root.requestIndex(nextIndex);
            event.accepted = true;
        }

        ScrollBar.horizontal: ScrollBar {
            policy: root.compact && categoryView.contentWidth
                > categoryView.width
                ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
        }

        ScrollBar.vertical: ScrollBar {
            policy: !root.compact && categoryView.contentHeight
                > categoryView.height
                ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
        }

        delegate: AbstractButton {
            font.family: ShellTheme.fontFamily
            id: categoryButton

            required property int index
            required property string categoryId
            required property string name
            property url iconSource: ""

            objectName: "launcherCategory-" + categoryId
            width: root.compact ? 132 : categoryView.width
            height: 48
            hoverEnabled: true
            focusPolicy: Qt.NoFocus
            checked: categoryId === root.selectedCategoryId

            Accessible.role: Accessible.PageTab
            Accessible.name: name
            Accessible.checked: checked
            Accessible.onPressAction: categoryButton.clicked()

            onClicked: {
                categoryView.currentIndex = index;
                categoryView.positionViewAtIndex(index, ListView.Contain);
                root.categoryRequested(categoryId);
            }

            background: Rectangle {
                radius: ControlMetrics.radius(height)
                color: categoryButton.down
                    ? ShellTheme.surfacePressed
                    : categoryButton.checked
                        ? ShellTheme.primaryContainer
                        : categoryButton.hovered
                            ? ShellTheme.surfaceHover : "transparent"
                border.width: categoryButton.checked || (ControlMetrics.precise && categoryButton.hovered) ? 1 : 0
                border.color: ShellTheme.primary

                Behavior on color {
                    ColorAnimation {
                        duration: root.animationsEnabled
                            ? ShellTheme.transitionDuration : 0
                    }
                }
            }

            contentItem: Row {
                spacing: 9
                leftPadding: root.compact ? 10 : 12
                rightPadding: root.compact ? 10 : 12

                Item {
                    width: 24
                    height: parent.height

                    Image {
                        id: categoryIcon

                        anchors.centerIn: parent
                        width: 20
                        height: 20
                        source: categoryButton.iconSource
                        sourceSize.width: 20
                        sourceSize.height: 20
                        fillMode: Image.PreserveAspectFit
                        asynchronous: true
                        visible: status === Image.Ready
                        Accessible.ignored: true
                    }

                    Text {
                        font.family: ShellTheme.fontFamily
                        anchors.centerIn: parent
                        visible: categoryIcon.status !== Image.Ready
                        text: categoryButton.name.length > 0
                            ? categoryButton.name.charAt(0).toUpperCase() : "?"
                        color: categoryButton.checked
                            ? root.selectedForeground
                            : ShellTheme.onSurfaceMuted
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                        textFormat: Text.PlainText
                        Accessible.ignored: true
                    }
                }

                Text {
                    font.family: ShellTheme.fontFamily
                    width: Math.max(0, parent.width - 24 - parent.spacing
                        - parent.leftPadding - parent.rightPadding)
                    height: parent.height
                    text: categoryButton.name
                    color: categoryButton.checked
                        ? root.selectedForeground
                        : ShellTheme.onSurface
                    font.pixelSize: 13
                    font.weight: categoryButton.checked
                        ? Font.DemiBold : Font.Normal
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                    maximumLineCount: 1
                    textFormat: Text.PlainText
                }
            }
        }
    }
}
