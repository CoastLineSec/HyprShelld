pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Item {
    id: space
    objectName: "workspace"
    required property var files
    required property var actions
    required property var library
    required property var details
    required property var transfers
    required property var recovery
    required property var opener
    property int current: 0
    readonly property int count: tabs.count
    readonly property var tab: pages.count > current ? pages.itemAt(current) : null
    readonly property var pane: tab?.activeView ?? null
    readonly property bool editing: tab?.editing ?? false
    readonly property bool blocked: editing || (tab?.writing ?? false)
    readonly property bool keys: visible && enabled && !!pane?.shortcuts
    signal newWindow(string path)
    signal closeWindow()

    ListModel { id: tabs }
    Component.onCompleted: addTab("")
    function addTab(path) {
        if (blocked || tabs.count >= 48)
            return;
        tabs.append({location: path});
        select(tabs.count - 1);
    }
    function select(index) {
        if (!blocked && index >= 0 && index < tabs.count) {
            current = index;
            Qt.callLater(() => {
                if (space.pane)
                    space.pane.focusView();
                strip.positionViewAtIndex(space.current, ListView.Contain);
            });
        }
    }
    function closeTab() {
        if (blocked)
            return;
        if (tabs.count === 1) {
            closeWindow();
            return;
        }
        const old = current;
        select(Math.max(0, old - 1));
        tabs.remove(old);
        select(current);
    }
    function split() {
        if (tab && !blocked)
            tab.toggle();
    }
    function cancelEdit() { pane?.cancelEdit(); }
    function reveal(path, names, properties) {
        if (blocked)
            return false;
        if (pane?.files.path && pane.files.path !== path)
            addTab(path);
        if (!pane || !path)
            return false;
        pane.reveal(path, names, properties);
        return true;
    }
    Shortcut { sequence: "Ctrl+T"; enabled: space.keys; onActivated: space.addTab(space.pane.files.path) }
    Shortcut { sequence: "Ctrl+N"; enabled: space.keys; onActivated: space.newWindow(space.pane.files.path) }
    Shortcut { sequence: "Ctrl+W"; enabled: space.keys; onActivated: space.closeTab() }
    Shortcut { sequence: "F3"; enabled: space.keys; onActivated: space.split() }
    Shortcut { sequence: "Ctrl+Tab"; enabled: space.keys; onActivated: space.select((space.current + 1) % tabs.count) }
    Shortcut { sequence: "Ctrl+Shift+Tab"; enabled: space.keys; onActivated: space.select((space.current + tabs.count - 1) % tabs.count) }

    ListView {
        id: strip
        objectName: "tabs"
        width: parent.width
        height: tabs.count > 1 ? 42 : 0
        visible: height > 0
        orientation: ListView.Horizontal
        clip: true
        model: tabs
        delegate: RowLayout {
            id: header
            required property int index
            width: Math.max(160, Math.min(240, strip.width / tabs.count))
            height: strip.height
            spacing: 0
            readonly property var pageItem: pages.count > index ? pages.itemAt(index) : null
            readonly property string path: pageItem?.activeView?.files.path ?? ""
            ShellItemDelegate {
                objectName: "tab-" + header.index
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.fillHeight: true
                text: header.path.split("/").pop() || "/"
                selectedOption: header.index === space.current
                ToolTip.text: header.path
                ToolTip.visible: hovered
                onClicked: space.select(header.index)
            }
            ShellToolButton {
                visible: header.index === space.current
                text: "×"
                Accessible.name: qsTr("Close tab")
                onClicked: space.closeTab()
            }
        }
    }

    component Pane: FilesView {
        id: panel
        required property string initial
        files: space.files.createPane(panel, initial)
        opener: space.opener
        actions: space.actions
        library: space.library
        details: space.details
        recovery: space.recovery
        transfers: space.transfers
        activePane: space.pane === panel && visible
        onOpenTab: path => space.addTab(path)
        onOpenWindow: path => space.newWindow(path)
        onSplit: space.split()
        onCloseTab: space.closeTab()
    }

    Repeater {
        id: pages
        model: tabs
        delegate: SplitView {
            id: page
            required property int index
            required property string location
            anchors.fill: parent
            anchors.topMargin: strip.height
            visible: index === space.current
            orientation: width < 780 ? Qt.Vertical : Qt.Horizontal
            property bool secondary: false
            readonly property var alternate: secondLoader.item
            readonly property var activeView: secondary && alternate ? alternate : primaryPane
            readonly property bool editing: primaryPane.editing || !!alternate?.editing
            readonly property bool writing: primaryPane.files.mutating || !!alternate?.files.mutating
            handle: Rectangle {
                implicitWidth: 5
                implicitHeight: 5
                color: SplitHandle.hovered ? ShellTheme.primary : ShellTheme.outline
            }
            function toggle() {
                secondary = false;
                if (!secondLoader.active) secondLoader.folder = primaryPane.files.path;
                secondLoader.active = !secondLoader.active;
                secondary = secondLoader.active;
                activeView.focusView();
            }
            Pane {
                id: primaryPane
                objectName: "leftPane"
                initial: page.location
                SplitView.preferredWidth: page.width / 2
                SplitView.preferredHeight: page.height / 2
                SplitView.minimumWidth: Math.min(330, page.width / 2)
                SplitView.minimumHeight: Math.min(245, page.height / 2)
                onActivated: page.secondary = false
            }
            Loader {
                id: secondLoader
                property string folder
                visible: active
                active: false
                SplitView.fillWidth: true
                SplitView.fillHeight: true
                SplitView.minimumWidth: active ? Math.min(330, page.width / 2) : 0
                SplitView.minimumHeight: active ? Math.min(245, page.height / 2) : 0
                sourceComponent: Pane {
                    objectName: "rightPane"
                    initial: secondLoader.folder
                    onActivated: page.secondary = true
                }
            }
        }
    }
}
