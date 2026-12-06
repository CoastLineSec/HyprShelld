pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import HyprShelld.UI
import "../../src/settings" as Settings

ApplicationWindow {
    id: window
    width: 720
    height: 800
    visible: true
    font.family: ShellTheme.fontFamily
    property alias page: page
    property alias configuration: config
    property alias runtime: runtime
    property alias idleRuntime: idleRuntime
    property alias loginRuntime: loginRuntime
    color: ShellTheme.canvas
    palette.window: ShellTheme.canvas
    palette.windowText: ShellTheme.onSurface
    palette.base: ShellTheme.card
    palette.text: ShellTheme.onSurface
    palette.button: ShellTheme.floating
    palette.buttonText: ShellTheme.onSurface
    palette.highlight: ShellTheme.primary
    palette.highlightedText: ShellTheme.primaryForeground
    palette.placeholderText: ShellTheme.onSurfaceMuted
    palette.mid: ShellTheme.outline
    palette.dark: ShellTheme.outlineStrong
    palette.light: ShellTheme.floating
    palette.disabled.text: ShellTheme.onSurfaceDisabled
    palette.disabled.buttonText: ShellTheme.onSurfaceDisabled

    QtObject {
        id: config
        property bool available: true
        property bool busy: false
        property bool lockLoginSettingsSupported: true
        property bool lockNotificationPrivacySupported: true
        property bool hideLockScreenNotifications: true
        function setHideLockScreenNotifications(value) {
            hideLockScreenNotifications = value;
            revisionToken = String(Number(revisionToken) + 1);
            revisionChanged();
        }
        property bool idleLockSettingsSupported: true
        property var idleLockSettings: ({version: 1, enabled: false, timeoutMinutes: 5, lockBeforeSleep: true})
        property int idleSaveCount: 0
        property var idleSaved: null
        signal idleLockMutationFinished(bool success, string revision)
        function setIdleLockSettings(value, revision) {
            idleSaveCount++;
            idleSaved = JSON.parse(JSON.stringify(value));
            expectedRevision = revision;
            busy = true;
            if (autoAccept) acceptIdle();
        }
        function acceptIdle() {
            idleLockSettings = idleSaved;
            revisionToken = String(Number(revisionToken) + 1);
            revisionChanged();
            busy = false;
            idleLockMutationFinished(true, revisionToken);
        }
        function failIdle() {
            lastErrorOperation = "idle-lock";
            lastErrorMessage = "Fixture locking save failed";
            busy = false;
            idleLockMutationFinished(false, revisionToken);
        }
        property bool sharedTypographySupported: true
        property bool wallpaperSupported: false
        property var wallpaperSettings: ({enabled: false})
        property string fontFamily: ""
        property string iconTheme: ""
        property string revisionToken: "1"
        property string lastErrorOperation: ""
        property string lastErrorMessage: ""
        property var lockLoginSettings: LockLayout.defaults()
        property bool shellBorderEnabled: true
        property int shellBorderWidth: 5
        property int shellBorderRadius: 15
        property string timeHourCycle: "24h"
        property string timeLocale: "en-US"
        property bool timeLeadingZero: false
        property bool timeShowPeriod: true
        property bool timeShowSeconds: false
        property int saveCount: 0
        property var lastSaved: null
        property string expectedRevision: ""
        property bool autoAccept: true
        signal revisionChanged()
        signal sharedTypographyChanged()
        signal sharedTypographyMutationFinished(bool success, string revision)
        signal lockLoginMutationFinished(bool success, string revision)
        function setLockLoginSettings(value, revision) {
            saveCount++;
            lastSaved = JSON.parse(JSON.stringify(value));
            expectedRevision = revision;
            busy = true;
            if (autoAccept) accept();
        }
        function accept() {
            lockLoginSettings = lastSaved;
            revisionToken = String(Number(revisionToken) + 1);
            revisionChanged();
            busy = false;
            lockLoginMutationFinished(true, revisionToken);
        }
        function fail() {
            lastErrorOperation = "lock-login";
            lastErrorMessage = "Fixture save failed";
            busy = false;
            lockLoginMutationFinished(false, revisionToken);
        }
        function setSharedTypography(font, icons, revision) {
            saveCount++;
            expectedRevision = revision;
            busy = true;
            fontFamily = font;
            iconTheme = icons;
            sharedTypographyChanged();
            revisionToken = String(Number(revisionToken) + 1);
            revisionChanged();
            busy = false;
            sharedTypographyMutationFinished(true, revisionToken);
        }
    }
    QtObject {
        id: runtime
        property bool requestPending: false
        property string runtimeStatus: "idle"
        property string statusText: "Ready for a manual lock request."
        property string errorText: ""
        property int requestCount: 0
        property int refreshCount: 0
        function refresh() { refreshCount++; }
        function requestLock() { requestCount++; requestPending = true; }
    }
    Settings.LockLoginPage {
        id: page
        anchors.fill: parent
        configuration: config
        runtime: window.runtime
        idleRuntime: window.idleRuntime
        loginRuntime: window.loginRuntime
        active: true
    }
    QtObject {
        id: idleRuntime
        property bool available: true
        property bool requestPending: false
        property string runtimeStatus: "disabled"
        property string statusText: "Automatic locking is disabled."
        property string errorText: ""
        property int retryCount: 0
        function retry() { retryCount++; }
        function refresh() {}
    }
    QtObject {
        id: loginRuntime
        property bool available: false
        property bool requestPending: false
        property string revisionToken: "7"
        property string enrolledUid: ""
        property bool callerEnrolled: false
        property string mode: "off"
        property bool enabled: false
        property bool restoreAvailable: false
        property string activationState: "disabled"
        property bool published: false
        property string publicationSerial: "0"
        property string publishedAt: ""
        property var publishedAppearance: ({})
        property string publicationStatus: "disabled"
        property string publicationRevision: ""
        property string publicationError: ""
        property string errorText: ""
        property int refreshCount: 0
        property int publishCount: 0
        property int adminCount: 0
        property string lastAction: ""
        property string lastMode: ""
        property string expectedRevision: ""
        function refresh() { refreshCount++; }
        function admin(action, revision) { adminCount++; lastAction = action; expectedRevision = revision; }
        function enroll(mode, revision) { lastMode = mode; admin("enroll", revision); }
        function revoke(revision) { admin("revoke", revision); }
        function enableLogin(revision) { admin("enable", revision); }
        function restoreLogin(revision) { admin("restore", revision); }
        function publishNow() { publishCount++; }
    }
}
