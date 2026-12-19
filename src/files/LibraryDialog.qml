pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI
import HyprShelld.Client

ShellAppDialog {
    id: panel
    required property var library
    required property var files
    property string folder
    property string tagPath
    readonly property bool tagging: tagPath.length > 0
    readonly property string kind: ["search", "favorite", "tag", "recent", "saved", "files", "folders"][scope.currentIndex] || "search"
    readonly property bool indexed: kind === "files" || kind === "folders"
    property bool session: false
    readonly property var indexedResults: kind === "files" ? SearchdController.fullFileModel : SearchdController.fullFolderModel
    signal selected(string path, var names)
    title: tagging ? qsTr("Add tag") : qsTr("Find and organize")
    modal: true
    focus: true
    anchors.centerIn: parent
    width: Math.min(720, parent.width - 24)
    height: Math.min(tagging ? 244 : 550, parent.height - 24)
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    function show(page, path = "") {
        tagPath = path;
        folder = files.path;
        scope.currentIndex = page;
        query.clear();
        open();
        search();
        query.forceActiveFocus();
    }
    function search() {
        if (!visible || tagging)
            return;
        if (indexed) {
            if (!session)
                SearchdController.beginSession();
            session = true;
            SearchdController.selectFullSource(kind);
            SearchdController.requestFullQuery(query.text);
        } else {
            if (session)
                SearchdController.endSession();
            session = false;
            library.find(kind, folder, query.text);
        }
        list.currentIndex = 0;
    }
    function choose(index) {
        if (index < 0 || index >= list.count)
            return;
        if (indexed) {
            const result = indexedResults.get(index);
            SearchdController.activateResult(result.resultId, result.resultKind, result.primaryActionId, "");
            return;
        }
        const row = library.results[index];
        if (kind === "saved") {
            folder = row.path;
            scope.currentIndex = 0;
            query.text = row.label;
            search();
            return;
        }
        const offset = row.path.lastIndexOf("/");
        panel.close();
        selected(row.path.substring(0, offset) || "/", row.path === "/" ? [] : [row.name]);
    }
    function saveTag() {
        if (library.save("tag", tagPath, query.text))
            accept();
    }
    onClosed: {
        delay.stop();
        if (session)
            SearchdController.endSession();
        session = false;
        library.cancel();
    }
    Timer { id: delay; interval: 250; onTriggered: panel.search() }
    contentItem: ColumnLayout {
        spacing: 9
        ShellComboBox {
            id: scope
            objectName: "libraryScope"
            Layout.fillWidth: true
            visible: !panel.tagging
            Accessible.name: qsTr("Search location")
            model: [qsTr("This folder and subfolders"), qsTr("Favorites"), qsTr("Tags"), qsTr("Recent"),
                    qsTr("Saved searches"), qsTr("Indexed files"), qsTr("Indexed folders")]
            onActivated: {
                query.clear();
                panel.folder = panel.files.path;
                panel.search();
            }
        }
        Label {
            visible: panel.tagging || panel.kind === "search" || panel.indexed
            Layout.fillWidth: true
            text: panel.tagging ? panel.tagPath : panel.indexed ? qsTr("Uses locations allowed in Settings → Search.") : panel.folder
            color: ShellTheme.onSurfaceMuted
            textFormat: Text.PlainText
            elide: Text.ElideMiddle
        }
        ShellTextField {
            id: query
            objectName: "libraryQuery"
            Layout.fillWidth: true
            maximumLength: 160
            placeholderText: panel.tagging ? qsTr("Tag name") : qsTr("Search by name")
            Accessible.name: placeholderText
            onTextEdited: if (!panel.tagging) delay.restart()
            onAccepted: {
                if (panel.tagging)
                    panel.saveTag();
                else if (delay.running) {
                    delay.stop();
                    panel.search();
                } else
                    panel.choose(list.currentIndex);
            }
            Keys.onDownPressed: { list.forceActiveFocus(); list.currentIndex = 0; }
        }
        Label {
            Layout.fillWidth: true
            visible: text.length > 0
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            color: ShellTheme.onSurfaceMuted
            text: panel.indexed ? (panel.kind === "files" ? SearchdController.fullFileErrorText : SearchdController.fullFolderErrorText)
                : panel.library.busy ? qsTr("Searching…") : panel.library.message
        }
        ListView {
            id: list
            objectName: "libraryResults"
            visible: !panel.tagging
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: panel.indexed ? panel.indexedResults : panel.library.results
            Keys.onReturnPressed: panel.choose(currentIndex)
            ScrollBar.vertical: ShellScrollBar {}
            Label {
                anchors.centerIn: parent
                visible: list.count === 0 && !panel.library.busy
                text: query.text ? qsTr("No matches") : panel.kind === "search" || panel.indexed ? qsTr("Enter a name to search") : qsTr("No saved items")
                color: ShellTheme.onSurfaceMuted
            }
            delegate: ShellItemDelegate {
                id: row
                required property int index
                readonly property var entry: panel.indexed ? panel.indexedResults.get(index) : panel.library.results[index]
                objectName: "result-" + index
                width: list.width
                height: 58
                selectedOption: ListView.isCurrentItem
                Accessible.name: primary.text
                onClicked: panel.choose(index)
                contentItem: Column {
                    Label {
                        id: primary
                        width: parent.width
                        color: ShellTheme.onSurface
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        text: panel.indexed ? row.entry?.title ?? "" : ((row.entry?.label || "") + (row.entry?.label ? "  ·  " : "") + (row.entry?.name || ""))
                    }
                    Label {
                        width: parent.width
                        textFormat: Text.PlainText
                        elide: Text.ElideMiddle
                        color: ShellTheme.onSurfaceMuted
                        text: (panel.indexed ? row.entry?.subtitle : row.entry?.path) ?? ""
                    }
                }
            }
        }
        Flow {
            Layout.fillWidth: true
            spacing: 6
            ShellButton {
                text: qsTr("Save search")
                visible: !panel.tagging && panel.kind === "search" && query.text.trim().length > 0
                onClicked: if (panel.library.save("saved", panel.folder, query.text)) panel.show(4)
            }
            ShellButton {
                visible: panel.kind === "recent"
                text: panel.library.remember ? qsTr("Stop remembering") : qsTr("Remember recent files")
                onClicked: panel.library.history(!panel.library.remember, false)
            }
            ShellButton {
                visible: panel.kind === "recent"
                text: qsTr("Clear recent")
                onClicked: panel.library.history(panel.library.remember, true)
            }
            ShellButton {
                visible: !panel.tagging && !panel.indexed && panel.kind !== "search" && list.count > 0
                text: qsTr("Remove")
                onClicked: panel.library.remove(panel.library.results[list.currentIndex])
            }
            ShellButton { objectName: "closeLibrary"; text: qsTr("Close"); onClicked: panel.reject() }
            ShellButton {
                visible: panel.tagging
                enabled: !!query.text.trim()
                text: qsTr("Add tag")
                onClicked: panel.saveTag()
            }
        }
    }
}
