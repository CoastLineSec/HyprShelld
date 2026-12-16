pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Frame {
    id: root
    property var runtime: null
    property bool unsavedLayout: false
    readonly property bool available: runtime !== null && runtime.available
    readonly property bool busy: runtime !== null && runtime.requestPending
    readonly property bool publishing: runtime !== null
        && ["preparing", "publishing"].includes(runtime.publicationStatus)
    property string confirmationAction: ""
    property string confirmationMode: "automatic"
    property string confirmationRevision: ""
    readonly property bool confirmationCurrent: available && confirmationRevision === runtime.revisionToken
    objectName: "loginSettingsCard"
    padding: SettingsMetrics.sectionPadding
    background: SettingsSectionBackground {}

    function confirm(action, mode) {
        if (!available || busy) return;
        confirmationAction = action;
        confirmationMode = mode || "automatic";
        confirmationRevision = runtime.revisionToken;
        confirmation.open();
    }
    function submit() {
        if (!confirmation.opened || !confirmationCurrent || busy) return;
        const action = confirmationAction;
        const revision = confirmationRevision;
        confirmation.close();
        if (action === "enroll") runtime.enroll(confirmationMode, revision);
        else if (action === "revoke") runtime.revoke(revision);
        else if (action === "enable") runtime.enableLogin(revision);
        else if (action === "restore") runtime.restoreLogin(revision);
    }
    function publicationText() {
        if (!available) return qsTr("Install the optional hyprshelld-login companion to share an appearance and manage the login screen. If it is installed, its system service may be unavailable.");
        if (runtime.publicationStatus === "preparing") return qsTr("Preparing a public copy of the saved appearance…");
        if (runtime.publicationStatus === "publishing") return qsTr("Publishing the prepared appearance…");
        if (runtime.published) return qsTr("Published %1 · appearance revision %2. The published preview shows this public copy, not your unsaved changes.")
            .arg(ShellTime.formatDateTime(new Date(runtime.publishedAt)) || qsTr("Not available"))
            .arg(runtime.publishedAppearance.configRevision || "—");
        return qsTr("No personal appearance is published. Login uses its packaged defaults.");
    }
    contentItem: ColumnLayout {
        spacing: 12
        Label {
            Layout.fillWidth: true
            text: qsTr("Login appearance")
            font.pixelSize: SettingsMetrics.headingSize
            color: ShellTheme.onSurface
            Accessible.role: Accessible.Heading
        }
        Label {
            Layout.fillWidth: true
            text: qsTr("Share the shell’s saved colors, wallpaper, font, icons, time display and layout with the login screen. One account provides the computer’s public appearance.")
            color: ShellTheme.onSurfaceMuted
            wrapMode: Text.Wrap
        }
        Label {
            objectName: "loginSharingStatus"
            Layout.fillWidth: true
            visible: root.available
            text: !root.available ? "" : root.runtime.mode === "off"
                ? qsTr("Appearance sharing is off.")
                : root.runtime.callerEnrolled
                    ? root.runtime.mode === "automatic" ? qsTr("Your saved appearance is shared automatically.")
                        : qsTr("Your appearance is shared only when you publish it.")
                    : qsTr("Account UID %1 provides the public appearance. Taking over requires administrator approval.").arg(root.runtime.enrolledUid)
            color: ShellTheme.onSurface
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
        }
        ShellComboBox {
            objectName: "loginPublicationMode"
            Layout.fillWidth: true
            Layout.minimumHeight: 44
            visible: root.available && root.runtime.callerEnrolled
            enabled: !root.busy
            model: [qsTr("Automatic publication"), qsTr("Manual publication")]
            currentIndex: root.runtime && root.runtime.mode === "manual" ? 1 : 0
            Accessible.name: qsTr("How your saved appearance is shared with login")
            onActivated: {
                const choice = currentIndex === 1 ? "manual" : "automatic";
                currentIndex = Qt.binding(() => root.runtime && root.runtime.mode === "manual" ? 1 : 0);
                if (choice !== root.runtime.mode) root.confirm("enroll", choice);
            }
        }
        Label {
            Layout.fillWidth: true
            visible: root.available && root.runtime.callerEnrolled
            text: root.runtime && root.runtime.mode === "automatic"
                ? qsTr("The shell configuration service publishes saved appearance changes, even after you close Settings. Fixed schedules choose the mode when login opens; an open login screen keeps its appearance. Solar and desktop-follow modes retain the last published mode.")
                : qsTr("Changes stay personal until you select Publish saved appearance. The login screen keeps its last published copy.")
            color: ShellTheme.onSurfaceMuted
            wrapMode: Text.Wrap
            font.pixelSize: 12
        }
        Flow {
            Layout.fillWidth: true
            spacing: 8
            ShellButton {
                objectName: "enrollLoginAutomatic"
                height: 44
                text: qsTr("Share automatically")
                visible: root.available && !root.runtime.callerEnrolled
                enabled: !root.busy
                onClicked: root.confirm("enroll", "automatic")
            }
            ShellButton {
                objectName: "enrollLoginManual"
                height: 44
                text: qsTr("Share manually")
                visible: root.available && !root.runtime.callerEnrolled
                enabled: !root.busy
                onClicked: root.confirm("enroll", "manual")
            }
            ShellButton {
                objectName: "publishLoginAppearance"
                height: 44
                text: root.publishing ? qsTr("Publishing…") : qsTr("Publish saved appearance")
                visible: root.available && root.runtime.callerEnrolled
                enabled: !root.busy && !root.publishing && !root.unsavedLayout
                    && root.runtime.publicationStatus !== "unavailable"
                onClicked: root.runtime.publishNow()
            }
            ShellButton {
                objectName: "revokeLoginSharing"
                height: 44
                text: qsTr("Stop sharing")
                visible: root.available && root.runtime.enrolledUid.length > 0
                enabled: !root.busy
                onClicked: root.confirm("revoke")
            }
        }
        Label {
            Layout.fillWidth: true
            visible: root.unsavedLayout
            text: qsTr("Save or discard the layout draft before publishing. Only saved settings are shared.")
            color: ShellTheme.onSurfaceMuted
            wrapMode: Text.Wrap
        }
        Label {
            objectName: "loginPublicationStatus"
            Layout.fillWidth: true
            text: root.publicationText()
            color: ShellTheme.onSurfaceMuted
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
        }
        Label {
            objectName: "loginPublicationError"
            Layout.fillWidth: true
            visible: root.available && (root.runtime.publicationError.length > 0
                || root.runtime.publicationStatus === "unavailable" && root.runtime.callerEnrolled)
            text: root.runtime ? root.runtime.publicationError || qsTr("The appearance publisher is unavailable. The previous public appearance is retained.") : ""
            color: ShellTheme.error
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
        }
        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: ShellTheme.outline }
        Label {
            Layout.fillWidth: true
            text: qsTr("Login at startup")
            font.pixelSize: SettingsMetrics.headingSize
            color: ShellTheme.onSurface
            Accessible.role: Accessible.Heading
        }
        Label {
            objectName: "loginActivationStatus"
            Layout.fillWidth: true
            text: !root.available ? qsTr("Startup selection cannot be checked right now.")
                : root.runtime.activationState === "conflict"
                    ? qsTr("The system’s login selection changed outside HyprShelld. Automatic replacement and restoration are blocked; inspect the display-manager service before continuing.")
                : root.runtime.enabled ? qsTr("HyprShelld login is selected for the next boot. This does not indicate which login manager is currently running.")
                    : qsTr("HyprShelld login is not selected. Publishing an appearance does not change your login manager.")
            color: root.available && root.runtime.activationState === "conflict" ? ShellTheme.error : ShellTheme.onSurfaceMuted
            wrapMode: Text.Wrap
        }
        Flow {
            Layout.fillWidth: true
            spacing: 8
            ShellButton {
                objectName: "enableLoginAtBoot"
                height: 44
                text: qsTr("Use at next boot…")
                visible: root.available && !root.runtime.enabled
                enabled: !root.busy && root.runtime.activationState !== "conflict"
                onClicked: root.confirm("enable")
            }
            ShellButton {
                objectName: "restorePreviousLogin"
                height: 44
                text: qsTr("Restore previous login…")
                visible: root.available && root.runtime.restoreAvailable
                enabled: !root.busy && root.runtime.activationState !== "conflict"
                onClicked: root.confirm("restore")
            }
            ShellButton {
                objectName: "refreshLoginStatus"
                height: 44
                text: qsTr("Refresh status")
                enabled: root.runtime !== null && !root.busy
                onClicked: root.runtime.refresh()
            }
        }
        Label {
            Layout.fillWidth: true
            text: qsTr("Administrator approval is required to change sharing or startup selection. These actions never stop your current session or restart the running login manager.")
            color: ShellTheme.onSurfaceMuted
            wrapMode: Text.Wrap
            font.pixelSize: 12
        }
        Label {
            objectName: "loginOperationError"
            Layout.fillWidth: true
            visible: root.runtime !== null && root.runtime.errorText.length > 0
            text: root.runtime ? root.runtime.errorText : ""
            color: ShellTheme.error
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            Accessible.role: Accessible.AlertMessage
        }
    }
    SettingsDialog {
        id: confirmation
        objectName: "loginConfirmation"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(540, parent ? parent.width - 32 : 540)
        height: Math.min(460, parent ? parent.height - 32 : 460)
        modal: true
        closePolicy: Popup.CloseOnEscape
        title: root.confirmationAction === "enroll" ? qsTr("Share your appearance?")
            : root.confirmationAction === "revoke" ? qsTr("Stop appearance sharing?")
            : root.confirmationAction === "enable" ? qsTr("Change login at next boot?") : qsTr("Restore previous login?")
        onOpened: Qt.callLater(() => { if (opened) cancel.forceActiveFocus(); })
        contentItem: SettingsScrollView {
            clip: true
            contentWidth: availableWidth
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            ColumnLayout {
                width: parent.width
                spacing: 16
                Label {
                    Layout.fillWidth: true
                    text: root.confirmationAction === "enroll"
                        ? qsTr("Your saved wallpaper copies, colors, font and icon names, clock format and layout will be public on this computer, including before sign-in. Private home paths and image metadata are not shared. Only share images you are comfortable making public. This replaces any other account’s permission to publish.")
                        : root.confirmationAction === "revoke"
                            ? qsTr("Stop this account from publishing further appearance changes. The last published appearance remains on this computer; it is not removed. This does not change the computer’s login selection.")
                        : root.confirmationAction === "enable"
                            ? qsTr("Select the packaged HyprShelld login for the next boot and save the previous display-manager selection. The current session and login manager keep running. Make sure you can access a recovery console before rebooting.")
                            : qsTr("Restore the display-manager selection saved when HyprShelld login was enabled. If there was no previous selection, no display manager will be selected. This takes effect on a later boot and does not end your session.")
                    color: ShellTheme.onSurface
                    wrapMode: Text.Wrap
                }
                Label {
                    Layout.fillWidth: true
                    visible: root.confirmationAction === "enroll"
                    text: root.confirmationMode === "automatic"
                        ? qsTr("Automatic sharing publishes saved appearance changes without another administrator prompt. It does not turn on HyprShelld login.")
                        : qsTr("Manual sharing publishes only when you select Publish saved appearance. It does not turn on HyprShelld login.")
                    color: ShellTheme.onSurfaceMuted
                    wrapMode: Text.Wrap
                }
                Label {
                    objectName: "loginConfirmationConflict"
                    Layout.fillWidth: true
                    visible: !root.confirmationCurrent
                    text: qsTr("Login state changed while this confirmation was open. Cancel, review the current state and confirm again.")
                    color: ShellTheme.error
                    wrapMode: Text.Wrap
                }
            }
        }
        footer: SettingsDialog.Actions {
            ShellButton {
                id: cancel
                objectName: "cancelLoginChange"
                text: qsTr("Cancel")
                implicitHeight: 44
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
                onClicked: confirmation.reject()
            }
            ShellButton {
                objectName: "confirmLoginChange"
                text: qsTr("Continue")
                implicitHeight: 44
                enabled: confirmation.opened && root.confirmationCurrent && !root.busy
                DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
                onClicked: root.submit()
            }
        }
    }
}
