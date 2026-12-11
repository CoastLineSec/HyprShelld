pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

FocusScope {
    id: root

    required property var tray
    required property var entry
    readonly property string appId: entry?.id || ""
    readonly property bool hidden: !!tray?.hidden.includes(appId)
    readonly property int position: tray?.appIds.indexOf(appId) ?? -1
    readonly property bool duplicate: (tray?.ordered.filter(row => row.id === appId).length ?? 0) > 1
    signal dismissRequested()

    objectName: "trayActions"
    focus: true
    clip: true
    function apply(action: string) {
        if (entry && tray?.edit(entry.token, action))
            dismissRequested();
    }
    Keys.onEscapePressed: dismissRequested()

    ShellButton {
        id: close
        objectName: "trayActionsClose"
        anchors.right: parent.right
        width: 32
        height: 32
        horizontalPadding: 0
        text: "×"
        Accessible.name: qsTr("Close")
        flat: true
        font.pixelSize: 18
        onClicked: root.dismissRequested()
    }
    Text {
        anchors.left: parent.left
        anchors.leftMargin: 10
        anchors.right: close.left
        height: 32
        verticalAlignment: Text.AlignVCenter
        text: root.entry?.title || root.appId
        textFormat: Text.PlainText
        elide: Text.ElideRight
        font.family: ShellTheme.fontFamily
        font.pixelSize: 15
        font.weight: Font.DemiBold
        color: ShellTheme.onSurface
    }
    Text {
        y: 32
        x: 10
        width: Math.max(0, parent.width - 20)
        color: ShellTheme.onSurfaceMuted
        font.family: ShellTheme.fontFamily
        font.pixelSize: 12
        textFormat: Text.PlainText
        text: root.duplicate ? qsTr("Applies to all icons from %1").arg(root.appId) : root.appId
        elide: Text.ElideRight
    }
    Flickable {
        id: body
        anchors.fill: parent
        anchors.topMargin: 58
        contentHeight: actions.height
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {}
        Column {
            id: actions
            width: body.width
            spacing: 2
            component Action: ShellButton {
                width: actions.width
                height: 36
                flat: true
                enabled: root.tray?.canEdit ?? false
                onActiveFocusChanged: {
                    if (activeFocus)
                        body.contentY = Math.max(0, Math.min(y, Math.max(body.contentY, y + height - body.height)));
                }
                Keys.onDownPressed: nextItemInFocusChain(true).forceActiveFocus(Qt.TabFocusReason)
                Keys.onUpPressed: nextItemInFocusChain(false).forceActiveFocus(Qt.BacktabFocusReason)
                Keys.onReturnPressed: click()
                Keys.onEnterPressed: click()
            }
            Action {
                objectName: "trayVisibilityAction"
                text: root.hidden ? qsTr("Show on bar") : qsTr("Hide in overflow")
                focus: true
                onClicked: root.apply(root.hidden ? "show" : "hide")
            }
            Action {
                objectName: "trayFirstAction"
                text: qsTr("Show first")
                enabled: !!root.tray?.canEdit && (root.hidden || root.position > 0)
                onClicked: root.apply("first")
            }
            Action {
                objectName: "trayEarlierAction"
                text: qsTr("Move earlier")
                enabled: !!root.tray?.canEdit && root.position > 0
                onClicked: root.apply("earlier")
            }
            Action {
                objectName: "trayLaterAction"
                text: qsTr("Move later")
                enabled: !!root.tray?.canEdit && root.position >= 0 && root.position < root.tray.appIds.length - 1
                onClicked: root.apply("later")
            }
        }
    }
}
