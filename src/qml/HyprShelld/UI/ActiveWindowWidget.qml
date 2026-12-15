pragma ComponentBehavior: Bound

import QtQuick

Item {
    id: root

    required property var displaySettings
    property string edge: "top"
    property bool active: true
    property bool selected: false
    property bool menuAvailable: false
    signal menuRequested()
    property string appName: ""
    property string windowTitle: ""
    property url iconSource: ""

    function singleLine(value: string): string {
        return value.slice(0, 1024).replace(/[\r\n\t\u2028\u2029]+/g, " ").trim();
    }

    readonly property string application: active ? singleLine(appName) || qsTr("Application") : ""
    readonly property string title: active && displaySettings.showTitle === true ? singleLine(windowTitle) : ""
    readonly property bool hasTitle: title.length > 0 && title !== application
    readonly property string summary: hasTitle ? application + " — " + title : application
    readonly property bool vertical: FrameGeometry.vertical(edge)
    readonly property bool withIcon: vertical || displaySettings.showIcon
    readonly property bool stacked: hasTitle && displaySettings.layout === "stacked"
    readonly property string emphasis: stacked ? displaySettings.emphasis : "equal"
    readonly property int alignment: !stacked ? Text.AlignLeft
        : displaySettings.stackAlignment === "right" ? Text.AlignRight
        : displaySettings.stackAlignment === "center" ? Text.AlignHCenter : Text.AlignLeft
    readonly property real textOffset: withIcon ? 38 : 8
    readonly property real naturalTextWidth: stacked ? Math.max(app.implicitWidth, caption.implicitWidth)
        : app.implicitWidth + (hasTitle ? 12 + caption.implicitWidth : 0)

    objectName: "activeWindowWidget"
    visible: active
    clip: true
    implicitHeight: active ? 40 : 0
    implicitWidth: !active ? 0 : vertical ? 40
        : Math.min(displaySettings.maxWidth, textOffset + Math.ceil(naturalTextWidth) + 8)
    Accessible.role: menuAvailable ? Accessible.Button : Accessible.StaticText
    Accessible.description: menuAvailable ? qsTr("Right-click for window controls") : ""
    Accessible.onPressAction: if (root.menuAvailable) root.menuRequested()
    Keys.onMenuPressed: if (root.menuAvailable) root.menuRequested()
    Keys.onReturnPressed: if (root.menuAvailable) root.menuRequested()
    Keys.onSpacePressed: if (root.menuAvailable) root.menuRequested()
    Accessible.name: summary
    Accessible.ignored: !active

    Rectangle {
        anchors.centerIn: parent
        width: parent.width
        height: Math.min(parent.height, 34)
        radius: ControlMetrics.radius(height)
        visible: root.selected || (root.menuAvailable && hover.hovered) || root.activeFocus
        color: ShellTheme.surfaceHover
        border.width: root.selected || root.activeFocus || ControlMetrics.precise ? 1 : 0
        border.color: root.activeFocus ? ShellTheme.primary : ShellTheme.outline
    }

    Item {
        id: icon
        objectName: "activeWindowIcon"
        visible: root.withIcon
        x: labels.visible ? 6 : Math.round((parent.width - width) / 2)
        anchors.verticalCenter: parent.verticalCenter
        width: Math.max(0, Math.min(24, parent.height - 4, parent.width - 4))
        height: width

        Image {
            id: artwork
            anchors.fill: parent
            source: root.active && root.withIcon ? root.iconSource : ""
            sourceSize: Qt.size(32, 32)
            fillMode: Image.PreserveAspectFit
        }
        Rectangle {
            anchors.fill: parent
            visible: artwork.status !== Image.Ready
            color: ShellTheme.primaryContainer
            radius: ControlMetrics.radius(height)
            Text {
                anchors.centerIn: parent
                text: Array.from(root.application)[0]?.toUpperCase() ?? ""
                textFormat: Text.PlainText
                font.family: ShellTheme.fontFamily
                font.pixelSize: Math.max(1, Math.floor(parent.height * 0.55))
                font.weight: Font.DemiBold
                color: ShellTheme.primaryContainerForeground
                Accessible.ignored: true
            }
        }
    }

    Item {
        id: labels
        x: root.textOffset
        width: Math.max(0, root.width - x - 8)
        visible: !root.vertical && width >= 14
        height: root.stacked ? app.height + caption.height : app.height
        anchors.verticalCenter: parent.verticalCenter
        readonly property bool inlineTitle: root.hasTitle && !root.stacked && width >= 50

        Text {
            id: app
            objectName: "activeWindowApp"
            width: labels.inlineTitle ? Math.min(Math.ceil(implicitWidth), Math.floor(labels.width * 0.46)) : labels.width
            text: root.application
            textFormat: Text.PlainText
            horizontalAlignment: root.alignment
            maximumLineCount: 1
            elide: Text.ElideRight
            font.family: ShellTheme.fontFamily
            font.pixelSize: !root.stacked ? 13 : root.emphasis === "title" ? 10 : root.emphasis === "app" ? 13 : 12
            font.weight: root.emphasis === "title" ? Font.Normal : Font.DemiBold
            color: root.emphasis === "title" ? ShellTheme.onSurfaceMuted : ShellTheme.onSurface
            Accessible.ignored: true
        }
        Rectangle {
            visible: labels.inlineTitle
            x: app.width + 5
            anchors.verticalCenter: parent.verticalCenter
            width: 2
            height: 2
            radius: 1
            color: ShellTheme.onSurfaceMuted
        }
        Text {
            id: caption
            objectName: "activeWindowTitle"
            visible: root.stacked || labels.inlineTitle
            x: root.stacked ? 0 : app.width + 12
            y: root.stacked ? app.height : 0
            width: Math.max(0, labels.width - x)
            text: root.hasTitle ? root.title : ""
            textFormat: Text.PlainText
            horizontalAlignment: root.alignment
            maximumLineCount: 1
            elide: Text.ElideRight
            font.family: ShellTheme.fontFamily
            font.pixelSize: !root.stacked ? 13 : root.emphasis === "app" ? 10 : root.emphasis === "title" ? 13 : 12
            font.weight: root.stacked && root.emphasis !== "app" ? Font.DemiBold : Font.Normal
            color: root.stacked && root.emphasis !== "app" ? ShellTheme.onSurface : ShellTheme.onSurfaceMuted
            Accessible.ignored: true
        }
    }

    HoverHandler { id: hover }
    BarToolTip {
        parent: root
        edge: root.edge
        visible: root.active && root.enabled && root.visible && !root.selected && hover.hovered
        text: root.summary
    }
}
