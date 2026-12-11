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
    property bool dropboxAvailable: false
    property bool protonMailAvailable: false
    property bool protonDriveAvailable: false
    property bool caldavAvailable: false
    property bool standardsAvailable: false
    property bool experimentalServicesAvailable: false
    property bool icloudDriveAvailable: false
    readonly property var providers: ["nextcloud", "google", "microsoft", "fastmail", "icloud", "yahoo", "mailbox", "synology", "custom", "caldav", "dropbox", "proton"]
    readonly property var names: [qsTr("Nextcloud"), qsTr("Google"), qsTr("Microsoft"), qsTr("Fastmail"), qsTr("iCloud"), qsTr("Yahoo"), qsTr("mailbox.org"), qsTr("Synology NAS"), qsTr("Custom server"), qsTr("CalDAV"), qsTr("Dropbox"), qsTr("Proton")]
    readonly property string currentText: names[currentIndex] || ""
    readonly property string currentProvider: providers[currentIndex] || ""
    signal focused(var item)
    implicitHeight: grid.implicitHeight
    Accessible.role: Accessible.Grouping
    Accessible.name: qsTr("Account provider")

    function available(index) {
        const provider = providers[index];
        if (provider === "nextcloud") return true;
        if (provider === "google") return googleAvailable;
        if (provider === "microsoft") return microsoftAvailable;
        if (provider === "fastmail") return fastmailAvailable || caldavAvailable || standardsAvailable;
        if (provider === "dropbox") return dropboxAvailable;
        if (provider === "proton") return protonMailAvailable || protonDriveAvailable;
        if (provider === "icloud") return caldavAvailable || standardsAvailable;
        if (provider === "yahoo") return caldavAvailable || standardsAvailable;
        if (provider === "mailbox" || provider === "synology") return standardsAvailable;
        if (provider === "custom") return standardsAvailable || caldavAvailable;
        return caldavAvailable;
    }
    function methodText(index) {
        if (!available(index)) return providers[index] === "proton"
            ? qsTr("Install an official companion") : qsTr("Build setup needed");
        const provider = providers[index];
        if (provider === "fastmail") {
            if (standardsAvailable && fastmailAvailable && caldavAvailable)
                return qsTr("Account, calendar, email or files");
            if (standardsAvailable && fastmailAvailable) return qsTr("Account, email or files");
            if (standardsAvailable && caldavAvailable) return qsTr("Calendar, email or files");
            if (standardsAvailable) return qsTr("Email or files");
            if (fastmailAvailable && caldavAvailable) return qsTr("Account or calendar");
            return fastmailAvailable ? qsTr("Account sign-in") : qsTr("Calendar app password");
        }
        if (provider === "dropbox") return qsTr("Files browser sign-in");
        if (provider === "proton") return protonMailAvailable && protonDriveAvailable
            ? qsTr("Mail Bridge or Drive CLI")
            : protonMailAvailable ? qsTr("Mail Bridge") : qsTr("Drive CLI");
        if (provider === "icloud") {
            if (experimentalServicesAvailable)
                return qsTr("Calendar, email, or Experimental Drive");
            return standardsAvailable && caldavAvailable ? qsTr("Calendar or email")
                : standardsAvailable ? qsTr("Email app password") : qsTr("Calendar app password");
        }
        if (provider === "yahoo")
            return standardsAvailable && caldavAvailable ? qsTr("Calendar or email")
                : standardsAvailable ? qsTr("Email app password") : qsTr("Calendar app password");
        if (provider === "mailbox") return qsTr("Email or files");
        if (provider === "synology") return qsTr("Configured email or files");
        if (provider === "custom") return caldavAvailable
            ? qsTr("Calendar, email or WebDAV") : qsTr("Email or WebDAV");
        if (provider === "caldav") return qsTr("Calendar app password");
        return qsTr("Browser sign-in");
    }
    function methodDescription(index) {
        const provider = providers[index];
        if (!available(index)) return provider === "proton"
            ? qsTr("Install and sign in through Proton's official Bridge or Drive CLI, then link it here")
            : ["google", "microsoft", "fastmail", "icloud", "yahoo", "custom", "caldav"].indexOf(provider) >= 0
            ? qsTr("Connection unavailable in this build; select for details")
            : qsTr("Connection unavailable in this build");
        if (provider === "fastmail") return standardsAvailable
            ? fastmailAvailable || caldavAvailable
                ? qsTr("Choose an available sign-in or independently authorized service")
                : qsTr("Choose Email or Files with dedicated app credentials")
            : fastmailAvailable && caldavAvailable
                ? qsTr("Choose browser account sign-in or a separate Calendar app password")
                : fastmailAvailable ? qsTr("Sign in to the account in your browser")
                : qsTr("Connect Calendar with a dedicated app password");
        if (provider === "dropbox") return qsTr("Connect Files with a dedicated provider authorization");
        if (provider === "proton") return qsTr("Link an existing official companion without copying its cloud session");
        if (provider === "icloud" && experimentalServicesAvailable) return icloudDriveAvailable
            ? qsTr("Connect Calendar or Email first, then add experimental iCloud Drive from the saved account. Drive uses a separate primary-password and two-factor flow.")
            : qsTr("Connect Calendar or Email first. Experimental iCloud Drive then requires exactly rclone 1.75.1 at /usr/bin/rclone; Calendar and Email remain independent.");
        if (provider === "icloud" || provider === "yahoo") return standardsAvailable && caldavAvailable
            ? qsTr("Choose Calendar or Email with a dedicated app password")
            : standardsAvailable ? qsTr("Connect Email with a dedicated app password")
            : qsTr("Connect Calendar with a dedicated app password");
        if (provider === "mailbox") return qsTr("Choose Email or Files with dedicated app credentials");
        if (provider === "synology") return qsTr("Connect explicitly configured NAS mail or WebDAV services");
        if (provider === "custom") return qsTr("Enter explicit standards-based server details for each available service");
        if (provider === "caldav") return qsTr("Calendar connection with an app password");
        return qsTr("Browser sign-in available");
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
            delegate: ShellButton {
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
                Accessible.description: root.methodDescription(index)
                onClicked: root.select(index)
                background: Rectangle {
                    radius: ControlMetrics.fieldRadius
                    color: choice.checked ? ShellTheme.primaryContainer : choice.hovered ? ShellTheme.surfaceHover : ShellTheme.card
                    border.width: choice.activeFocus ? 2 : 1
                    border.color: choice.checked || choice.activeFocus || (ControlMetrics.precise && choice.hovered)
                        ? ShellTheme.primary : ShellTheme.outline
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
                            objectName: "accountProviderMethod-" + choice.modelData
                            Layout.fillWidth: true
                            text: root.methodText(choice.index)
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
