pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

FocusScope {
    id: root
    property int currentIndex: 0
    property bool googleAvailable: false
    property bool microsoftAvailable: false
    property bool fastmailAvailable: false
    property bool caldavAvailable: false
    readonly property var providers: ["nextcloud", "google", "microsoft", "fastmail", "icloud", "yahoo", "caldav"]
    readonly property var names: [qsTr("Nextcloud"), qsTr("Google"), qsTr("Microsoft"), qsTr("Fastmail"), qsTr("iCloud"), qsTr("Yahoo"), qsTr("CalDAV")]
    readonly property string currentText: names[currentIndex] || ""
    readonly property string currentProvider: providers[currentIndex] || ""
    signal focused(var item)
    implicitHeight: grid.implicitHeight
    Accessible.role: Accessible.Grouping
    Accessible.name: qsTr("Account provider")

    function available(index) {
        return index === 0 || (index === 1 ? googleAvailable : index === 2 ? microsoftAvailable : index === 3 ? fastmailAvailable || caldavAvailable : caldavAvailable);
    }
    function select(index) {
        currentIndex = Math.max(0, Math.min(providers.length - 1, index));
        choices.itemAt(currentIndex).forceActiveFocus();
    }
    Keys.onPressed: event => {
        const mirrored = root.LayoutMirroring.enabled;
        if (event.key === Qt.Key_Down) select(currentIndex + 1);
        else if (event.key === Qt.Key_Up) select(currentIndex - 1);
        else if (event.key === Qt.Key_Right) select(currentIndex + (mirrored ? -1 : 1));
        else if (event.key === Qt.Key_Left) select(currentIndex + (mirrored ? 1 : -1));
        else if (event.key === Qt.Key_Home) select(0);
        else if (event.key === Qt.Key_End) select(providers.length - 1);
        else return;
        event.accepted = true;
    }

    GridLayout {
        id: grid
        width: parent.width
        columns: width >= 340 ? 2 : 1
        rowSpacing: 8
        columnSpacing: 8
        Repeater {
            id: choices
            model: root.providers
            delegate: Button {
                id: choice
                required property int index
                required property string modelData
                objectName: "accountProviderChoice-" + modelData
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.preferredWidth: 1
                implicitHeight: Math.max(76, labels.implicitHeight + 24)
                padding: 12
                checkable: true
                checked: root.currentIndex === index
                focus: checked
                activeFocusOnTab: checked
                onActiveFocusChanged: if (activeFocus) root.focused(this)
                Accessible.role: Accessible.RadioButton
                Accessible.name: root.names[index]
                Accessible.description: root.available(index) ? index >= 3 && root.caldavAvailable ? qsTr("Calendar connection with an app password") : qsTr("Browser sign-in available") : qsTr("Connection unavailable in this build; select for details")
                onClicked: root.select(index)
                background: Rectangle {
                    radius: 12
                    color: choice.checked ? ShellTheme.primaryContainer : choice.hovered ? ShellTheme.surfaceHover : ShellTheme.card
                    border.width: choice.activeFocus ? 2 : 1
                    border.color: choice.checked || choice.activeFocus ? ShellTheme.primary : ShellTheme.outline
                }
                contentItem: RowLayout {
                    spacing: 10
                    AccountProviderIcon {
                        provider: choice.modelData
                        Layout.preferredWidth: 32
                        Layout.preferredHeight: 32
                    }
                    ColumnLayout {
                        id: labels
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        spacing: 3
                        Label {
                            Layout.fillWidth: true
                            text: root.names[choice.index]
                            color: choice.checked ? ShellTheme.primaryContainerForeground : ShellTheme.onSurface
                            font.weight: Font.DemiBold
                            wrapMode: Text.Wrap
                        }
                        Label {
                            Layout.fillWidth: true
                            text: !root.available(choice.index) ? qsTr("Build setup needed")
                                : choice.index >= 3 && root.caldavAvailable ? qsTr("App password") : qsTr("Browser sign-in")
                            font.pixelSize: 11
                            color: choice.checked ? ShellTheme.primaryContainerForeground : ShellTheme.onSurfaceMuted
                            wrapMode: Text.Wrap
                        }
                    }
                }
            }
        }
    }
}
