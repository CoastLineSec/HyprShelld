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
    property var preferences: null
    property var secretFolder: null
    signal showSecretFolder()
    property var pins: null
    property var session: null
    property string initialFolder: ""
    readonly property var options: preferences?.values ?? ({})
    property var recentlyClosed: []
    property int current: 0
    readonly property int count: tabs.count
    readonly property var tab: pageAt(current)?.view ?? null
    readonly property var pane: tab?.activeView ?? null
    readonly property bool editing: tab?.editing ?? false
    readonly property bool blocked: editing || (tab?.writing ?? false)
    readonly property bool keys: visible && enabled && !!pane?.shortcuts
    signal newWindow(string path)
    signal closeWindow()

    ListModel { id: tabs }
    Component.onCompleted: {
        const saved = !initialFolder && session ? session.startup(options) : null;
        if (saved?.tabs?.length) {
            // Select before populating so only the foreground tab loads its panes.
            current = saved.current;
            for (const entry of saved.tabs)
                append(entry, options.split, true);
            select(current);
        } else {
            addTab(initialFolder);
        }
    }
    function append(entry, split, restored = false) {
        const other = entry.other || (split ? entry.location || "~" : "");
        tabs.append({location: entry.location, other, secondary: !!entry.secondary, restored});
    }
    function addTab(path) {
        if (blocked || tabs.count >= 48)
            return false;
        append({location: path}, options.split);
        select(tabs.count - 1);
        return true;
    }
    function pageAt(index): var {
        return pages.count > index ? pages.itemAt(index) : null;
    }
    function snapshot(index) {
        const page = pageAt(index);
        if (page.view)
            return page.view.snapshot();
        return {location: page.location, other: page.other, secondary: page.secondary};
    }
    function saveSession() {
        if (!session || options.startup !== "restore")
            return true;
        const entries = [];
        for (let n = 0; n < tabs.count; ++n)
            entries.push(snapshot(n));
        return preferences.saveSession(entries, current);
    }
    function reopenTab() {
        if (blocked || tabs.count >= 48)
            return;
        while (recentlyClosed.length) {
            const entry = recentlyClosed[0];
            recentlyClosed = recentlyClosed.slice(1);
            const available = session ? session.available(entry) : entry;
            if (available.location) {
                append(available, false);
                select(tabs.count - 1);
                return;
            }
        }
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
        const entry = snapshot(old);
        const available = session ? session.available(entry) : entry;
        if (available.location)
            recentlyClosed = [available, ...recentlyClosed.slice(0, 15)];
        select(Math.max(0, old - 1));
        tabs.remove(old);
        select(current);
    }
    function split() {
        if (tab && !blocked)
            tab.toggle();
    }
    function switchPane() {
        if (tab?.alternate && !blocked) {
            tab.secondary = !tab.secondary;
            tab.activeView.focusView();
        }
    }
    function cancelEdit() { pane?.cancelEdit(); }
    function reveal(path, names, properties) {
        if (blocked || !path)
            return false;
        const previous = pane?.request?.path || pane?.files.path || pane?.initial;
        if (previous && previous !== path && !addTab(path))
            return false;
        if (!pane)
            return false;
        pane.reveal(path, names, properties);
        return true;
    }
    Shortcut { sequence: "Ctrl+T"; enabled: space.keys; onActivated: space.addTab(space.pane.files.path) }
    Shortcut { sequence: "Ctrl+Shift+T"; enabled: space.keys && !!space.pane?.canReopenTab; onActivated: space.reopenTab() }
    Shortcut { sequence: "Ctrl+F3"; enabled: space.keys && !!space.tab?.alternate; onActivated: space.switchPane() }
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
            readonly property var pageItem: space.pageAt(index)
            readonly property string path: pageItem?.view?.activeView?.files.path
                || (pageItem?.secondary ? pageItem?.other : pageItem?.location) || ""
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
        externalActions: true
        required property string initial
        files: space.files.createPane(panel, initial)
        preferences: space.preferences
        secretFolder: space.secretFolder
        onShowSecretFolder: space.showSecretFolder()
        pins: space.pins
        canReopenTab: space.recentlyClosed.length > 0 && tabs.count < 48
        opener: space.opener.createPane(panel)
        actions: space.actions
        library: space.library.createPane(panel)
        details: space.details
        recovery: space.recovery
        transfers: space.transfers
        activePane: space.pane === panel && visible
        onOpenTab: path => space.addTab(path)
        onOpenWindow: path => space.newWindow(path)
        onSplit: space.split()
        onCloseTab: space.closeTab()
        onReopenTab: space.reopenTab()
        onSwitchPane: space.switchPane()
    }

    Repeater {
        id: pages
        model: tabs
        delegate: Loader {
            id: host
            required property int index
            required property string location
            required property string other
            required property bool secondary
            required property bool restored
            readonly property var view: item
            anchors.fill: parent
            anchors.topMargin: strip.height
            visible: index === space.current
            active: index === space.current
            onLoaded: {
                // Keep each visited pane alive with its selection and history.
                active = true;
                view.secondary = !!view.start.secondary && !!view.alternate;
                view.activeView.focusView();
            }
            sourceComponent: SplitView {
                id: page
                // Preserve toolbar space even with a forced side-by-side layout.
                orientation: width < 665 || (height >= 495 && (space.options.splitOrientation === "vertical"
                    || (space.options.splitOrientation !== "horizontal" && width < 780))) ? Qt.Vertical : Qt.Horizontal
                property bool secondary: false
                // An inactive restored tab may first open long after startup.
                readonly property var start: {
                    const entry = {location: host.location, other: host.other, secondary: host.secondary};
                    return host.restored && space.session ? space.session.available(entry) : entry;
                }
                readonly property var alternate: secondLoader.item
                readonly property var activeView: secondary && alternate ? alternate : primaryPane
                readonly property bool editing: primaryPane.editing || !!alternate?.editing
                readonly property bool writing: primaryPane.files.mutating || !!alternate?.files.mutating
                    || primaryPane.opener.busy || !!alternate?.opener.busy
                handle: Rectangle {
                    implicitWidth: 5
                    implicitHeight: 5
                    color: SplitHandle.hovered ? ShellTheme.primary : ShellTheme.outline
                }
                function snapshot() {
                    return {location: primaryPane.files.path || primaryPane.initial,
                            other: alternate?.files.path || alternate?.initial || "", secondary};
                }
                function toggle() {
                    secondary = false;
                    if (!secondLoader.active)
                        secondLoader.folder = primaryPane.files.path || primaryPane.initial;
                    secondLoader.active = !secondLoader.active;
                    secondary = secondLoader.active;
                    activeView.focusView();
                }
                Component.onCompleted: {
                    if (start.other)
                        secondLoader.active = true;
                }
                Pane {
                    id: primaryPane
                    objectName: "leftPane"
                    initial: page.start.location || ""
                    opposite: page.alternate?.files ?? null
                    SplitView.preferredWidth: page.width / 2
                    SplitView.preferredHeight: page.height / 2
                    SplitView.minimumWidth: Math.min(330, page.width / 2)
                    SplitView.minimumHeight: Math.min(245, page.height / 2)
                    onActivated: page.secondary = false
                }
                Loader {
                    id: secondLoader
                    property string folder: page.start.other || ""
                    visible: active
                    active: false
                    SplitView.fillWidth: true
                    SplitView.fillHeight: true
                    SplitView.minimumWidth: active ? Math.min(330, page.width / 2) : 0
                    SplitView.minimumHeight: active ? Math.min(245, page.height / 2) : 0
                    sourceComponent: Pane {
                        objectName: "rightPane"
                        initial: secondLoader.folder
                        opposite: primaryPane.files
                        onActivated: page.secondary = true
                    }
                }
            }
        }
    }
}
