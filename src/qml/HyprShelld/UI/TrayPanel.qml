pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

FocusScope {
    id: root

    required property TrayButton trigger
    required property var client
    readonly property bool vertical: trigger?.vertical ?? false
    readonly property bool organizing: trigger?.organizing ?? false
    readonly property bool showingMenu: !organizing && (!trigger?.overflow || !!client.menuToken)
    readonly property bool offerActions: !!trigger?.tray?.organizer && !client.menuCanGoBack
        && !!application && trigger.tray.validId(application.id)
    readonly property var application: showingMenu
        ? client.items.find(row => row.token === client.menuToken) : null
    readonly property bool canGoBack: !!trigger?.overflow || client.menuCanGoBack
    signal dismissRequested()

    objectName: "trayPanel"
    focus: true
    clip: true

    function goBack() {
        if (client.menuCanGoBack)
            client.back();
        else if (trigger?.overflow)
            client.closeMenu();
        else
            dismissRequested();
    }

    function choose(row: var) {
        if (client.menuBusy || !row?.enabled || row.separator)
            return;
        if (row.hasChildren)
            client.enterSubmenu(row.id);
        else if (client.trigger(row.id))
            dismissRequested();
    }

    function move(step: int) {
        const entries = client.menuEntries;
        for (let i = 1; i <= entries.length; ++i) {
            const index = (menu.currentIndex + i * step + entries.length) % entries.length;
            if (entries[index]?.enabled && !entries[index].separator) {
                menu.currentIndex = index;
                return;
            }
        }
    }

    Keys.onEscapePressed: dismissRequested()

    Loader {
        id: actions
        anchors.fill: parent
        anchors.margins: 10
        active: root.organizing
        focus: active
        sourceComponent: TrayActions {
            tray: root.trigger?.tray ?? null
            entry: root.client.items.find(row => row.token === root.trigger?.organizeToken)
            onDismissRequested: root.dismissRequested()
        }
    }

    ListView {
        id: strip
        readonly property int cell: root.trigger?.stripCell ?? 36
        objectName: "trayOverflowList"
        anchors.fill: parent
        anchors.margins: 10
        visible: !root.showingMenu && !root.organizing
        focus: visible
        orientation: root.vertical ? ListView.Vertical : ListView.Horizontal
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        model: root.trigger?.overflowItems || []
        acceptedButtons: Qt.NoButton
        keyNavigationWraps: true
        ScrollBar.vertical: ScrollBar { policy: root.vertical ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff }
        ScrollBar.horizontal: ScrollBar { policy: root.vertical ? ScrollBar.AlwaysOff : ScrollBar.AsNeeded }
        WheelHandler {
            enabled: !root.vertical && strip.contentWidth > strip.width
            onWheel: event => {
                const dx = event.pixelDelta.y || event.angleDelta.y / 120 * strip.cell;
                strip.contentX = Math.max(0, Math.min(strip.contentWidth - strip.width, strip.contentX - dx));
                event.accepted = true;
            }
        }
        delegate: TrayButton {
            required property var modelData
            entry: modelData
            tray: root.trigger?.tray ?? null
            inPanel: true
            onOrganizeRequested: itemToken => root.trigger?.showActions(itemToken)
            client: root.client
            edge: root.trigger?.edge ?? "top"
            iconResolver: root.trigger?.iconResolver
            width: root.vertical ? strip.width : strip.cell
            height: root.vertical ? strip.cell : strip.height
            onPanelRequested: root.client.openMenu(token)
            onActivated: root.dismissRequested()
        }
    }

    Item {
        anchors.fill: parent
        anchors.margins: 10
        visible: root.showingMenu
        ShellButton {
            id: back
            objectName: "trayMenuBack"
            visible: root.canGoBack
            text: "‹"
            Accessible.name: qsTr("Back")
            flat: true
            width: 32
            height: 32
            font.pixelSize: 22
            horizontalPadding: 0
            onClicked: root.goBack()
        }
        Text {
            objectName: "trayMenuTitle"
            anchors.left: parent.left
            anchors.leftMargin: back.visible ? back.width + 4 : 10
            anchors.right: close.left
            anchors.rightMargin: 6
            height: 32
            verticalAlignment: Text.AlignVCenter
            font.family: ShellTheme.fontFamily
            font.weight: Font.DemiBold
            font.pixelSize: 15
            color: ShellTheme.onSurface
            text: root.application?.title || root.application?.id || qsTr("Application")
            textFormat: Text.PlainText
            elide: Text.ElideRight
        }
        ShellButton {
            id: close
            objectName: "trayMenuClose"
            anchors.right: parent.right
            width: 32
            height: 32
            horizontalPadding: 0
            text: "×"
            font.pixelSize: 18
            Accessible.name: qsTr("Close menu")
            flat: true
            onClicked: root.dismissRequested()
        }
        ShellButton {
            id: organize
            objectName: "trayOrganize"
            visible: root.offerActions
            enabled: !!root.trigger?.tray?.canEdit
            anchors.bottom: parent.bottom
            width: parent.width
            height: 34
            text: qsTr("Organize icon…")
            onClicked: root.trigger.showActions(root.client.menuToken)
        }
        ListView {
            id: menu
            objectName: "trayMenu"
            anchors.fill: parent
            anchors.topMargin: 38
            anchors.bottomMargin: organize.visible ? 38 : 0
            focus: root.showingMenu
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
            model: root.client.menuEntries
            keyNavigationEnabled: false
            onModelChanged: {
                currentIndex = -1;
                root.move(1);
                positionViewAtBeginning();
            }
            Keys.onUpPressed: root.move(-1)
            Keys.onDownPressed: root.move(1)
            Keys.onLeftPressed: root.goBack()
            Keys.onBackPressed: root.goBack()
            Keys.onRightPressed: {
                const row = root.client.menuEntries[currentIndex];
                if (row?.hasChildren)
                    root.choose(row);
            }
            Keys.onReturnPressed: root.choose(root.client.menuEntries[currentIndex])
            Keys.onEnterPressed: root.choose(root.client.menuEntries[currentIndex])
            Keys.onSpacePressed: root.choose(root.client.menuEntries[currentIndex])
            delegate: AbstractButton {
                id: action
                required property var modelData
                required property int index
                objectName: "trayMenuEntry-" + modelData.id
                width: menu.width
                height: modelData.separator ? 9 : 34
                enabled: modelData.enabled && !modelData.separator && !root.client.menuBusy
                hoverEnabled: true
                focusPolicy: Qt.NoFocus
                text: modelData.label
                Accessible.name: text
                Accessible.ignored: modelData.separator
                Accessible.checkable: !!modelData.toggleType
                Accessible.checked: modelData.toggleState === 1
                onHoveredChanged: { if (hovered && enabled) menu.currentIndex = index; }
                onClicked: root.choose(modelData)
                background: ControlSurface {
                    visible: !action.modelData.separator
                    flat: true
                    pressed: action.down
                    hovered: action.enabled && (action.hovered || (menu.activeFocus && menu.currentIndex === action.index))
                }
                contentItem: Item {
                    Rectangle {
                        visible: action.modelData.separator
                        anchors.centerIn: parent
                        height: 1
                        width: Math.max(0, parent.width - 20)
                        color: ShellTheme.outline
                    }
                    Text {
                        width: 30
                        height: parent.height
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        font.pixelSize: 14
                        color: action.enabled ? ShellTheme.primary : ShellTheme.onSurfaceDisabled
                        text: action.modelData.toggleState !== 1 ? ""
                            : action.modelData.toggleType === "radio" ? "●" : action.modelData.toggleType ? "✓" : ""
                    }
                    Text {
                        visible: !action.modelData.separator
                        anchors.fill: parent
                        anchors.leftMargin: 30
                        anchors.rightMargin: 24
                        verticalAlignment: Text.AlignVCenter
                        text: action.text
                        textFormat: Text.PlainText
                        font.family: ShellTheme.fontFamily
                        font.pixelSize: 14
                        color: action.enabled ? ShellTheme.onSurface : ShellTheme.onSurfaceDisabled
                        elide: Text.ElideRight
                    }
                    Text {
                        anchors.right: parent.right
                        anchors.rightMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        visible: action.modelData.hasChildren
                        text: "›"
                        color: ShellTheme.onSurfaceMuted
                        font.pixelSize: 18
                    }
                }
            }
        }
        Column {
            anchors.centerIn: menu
            width: menu.width
            visible: menu.count === 0
            spacing: 6
            Text {
                width: parent.width
                text: root.client.menuBusy ? qsTr("Loading menu…") : root.client.menuError || qsTr("No actions available")
                textFormat: Text.PlainText
                color: ShellTheme.onSurfaceMuted
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
            }
            ShellButton {
                anchors.horizontalCenter: parent.horizontalCenter
                visible: !!root.client.menuError
                text: qsTr("Try again")
                onClicked: root.client.openMenu(root.client.menuToken)
            }
        }
    }
}
