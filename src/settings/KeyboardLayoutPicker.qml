pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI
import "KeyboardLayouts.js" as Layouts

ColumnLayout {
    id: root

    required property var catalog
    required property var chosen
    readonly property var matches: visible ? Layouts.matches(catalog, search.text, chosen) : []
    readonly property var selection: matches[results.currentIndex] ?? null
    signal addRequested()

    spacing: 8
    onMatchesChanged: {
        results.currentIndex = matches.length ? 0 : -1;
        results.positionViewAtBeginning();
    }
    onVisibleChanged: {
        if (visible) {
            search.clear();
            search.forceActiveFocus();
        }
    }

    ShellTextField {
        id: search
        objectName: "layoutSearch"
        Layout.fillWidth: true
        implicitHeight: 42
        placeholderText: qsTr("Search by language, layout code or variant")
        Accessible.name: qsTr("Search keyboard layouts")
        selectByMouse: true
        Keys.onDownPressed: results.incrementCurrentIndex()
        Keys.onUpPressed: results.decrementCurrentIndex()
        onAccepted: if (root.selection) results.forceActiveFocus()
    }

    ListView {
        id: results
        objectName: "layoutSearchResults"
        Layout.fillWidth: true
        Layout.preferredHeight: 176
        clip: true
        model: root.matches
        highlightMoveDuration: 0
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {}
        Keys.onReturnPressed: root.addRequested()
        Keys.onEnterPressed: root.addRequested()

        delegate: ShellItemDelegate {
            id: result

            required property int index
            required property var modelData
            objectName: "layoutResult-" + index
            width: results.width - 12
            height: 44
            selectedOption: ListView.isCurrentItem
            Accessible.name: modelData.name + " " + modelData.code + " " + modelData.variant
            contentItem: RowLayout {
                Label {
                    Layout.fillWidth: true
                    text: result.modelData.name
                    textFormat: Text.PlainText
                    color: ShellTheme.onSurface
                    elide: Text.ElideRight
                }
                Label {
                    text: result.modelData.code.toUpperCase() + (result.modelData.variant ? " · " + result.modelData.variant : "")
                    textFormat: Text.PlainText
                    color: result.selectedOption ? ShellTheme.primary : ShellTheme.onSurfaceMuted
                }
            }
            onClicked: results.currentIndex = index
        }
        Label {
            anchors.centerIn: parent
            visible: root.matches.length === 0
            text: qsTr("No more matching layouts. Try a different name or code.")
            color: ShellTheme.onSurfaceMuted
        }
    }
}
