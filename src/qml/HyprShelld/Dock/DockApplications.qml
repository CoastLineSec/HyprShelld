pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import Quickshell.Wayland
import HyprShelld.Client
import "DockApplicationModel.js" as Model

QtObject {
    id: root

    readonly property var catalog: Model.indexEntries(DesktopEntries.applications.values)
    readonly property var anonymousKey: Model.anonymousKeys()
    readonly property var items: Model.project(ToplevelManager.toplevels.values, catalog,
        ConfigClient.dockPinnedDesktopIds, DockSettingsLauncher.settingsDesktopId, qsTr("HyprShelld Settings"), anonymousKey)

    function activateRunning(item): bool {
        const current = root.items.find(row => row.key === item.key);
        return !!current && Model.activateNext(current.windows);
    }
}
