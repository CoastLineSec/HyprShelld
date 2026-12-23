pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Page {
    id: root
    required property var configuration
    required property var runtime
    property var idleRuntime: null
    property var loginRuntime: null
    readonly property bool publishedPreview: previewMode === "published"
    readonly property var publicProfile: loginRuntime !== null && loginRuntime.available
        && loginRuntime.published && loginRuntime.publishedAppearance.layout ? loginRuntime.publishedAppearance : null
    readonly property bool publicAvailable: publicProfile !== null
    readonly property bool lockNotificationsHidden: !configuration.available || configuration.lockNotificationPrivacySupported !== true
        || configuration.hideLockScreenNotifications
    readonly property bool idleDirty: idleCard.dirty
    readonly property bool idleConflict: idleCard.conflict
    property var wallpaperRuntime: null
    property bool active: false
    property var draft: LockLayout.defaults()
    property var trusted: LockLayout.defaults()
    property string draftRevision: ""
    property bool initialized: false
    property bool externalChangeWhileEditing: false
    property bool saving: false
    property string selectedElement: "clock"
    property string previewMode: "lock"
    property string previewPath: ""
    property url previewUrl: ""
    property int previewToken: 0
    readonly property bool supported: configuration.available && configuration.lockLoginSettingsSupported
    readonly property bool draftDirty: initialized && JSON.stringify(draft) !== JSON.stringify(trusted)
    readonly property bool editable: supported && !configuration.busy && !saving && !externalChangeWhileEditing
    readonly property real borderWidth: configuration.shellBorderEnabled ? configuration.shellBorderWidth : 0
    readonly property string layoutError: LockLayout.validate(draft, borderWidth)
    readonly property string errorText: configuration.lastErrorOperation === "lock-login"
        ? configuration.lastErrorMessage : ""
    readonly property var anchorsList: [
        {value: "top-left", label: qsTr("Top left")}, {value: "top-center", label: qsTr("Top center")},
        {value: "top-right", label: qsTr("Top right")}, {value: "center-left", label: qsTr("Center left")},
        {value: "center", label: qsTr("Center")}, {value: "center-right", label: qsTr("Center right")},
        {value: "bottom-left", label: qsTr("Bottom left")}, {value: "bottom-center", label: qsTr("Bottom center")},
        {value: "bottom-right", label: qsTr("Bottom right")}]
    signal pageRequested(string page)
    objectName: "lockLoginPage"
    background: Rectangle { color: ShellTheme.canvas }

    function revealNotificationPrivacy() {
        options.revealTarget(privacySwitch);
    }

    function copy(value) { return JSON.parse(JSON.stringify(value)); }
    function load() {
        if (!supported) return;
        trusted = copy(configuration.lockLoginSettings);
        draft = copy(trusted);
        draftRevision = configuration.revisionToken;
        externalChangeWhileEditing = false;
        initialized = true;
    }
    function observe() {
        if (!supported) return;
        const saved = JSON.stringify(configuration.lockLoginSettings);
        // PropertiesChanged may arrive after the method reply. An identical
        // saved value is convergence, not an external-edit conflict.
        if (!initialized || !draftDirty || saved === JSON.stringify(draft)) load();
        else if (saved === JSON.stringify(trusted)) draftRevision = configuration.revisionToken;
        else externalChangeWhileEditing = true;
    }
    function change(field, value) {
        if (!editable) return;
        const next = copy(draft);
        next[field] = value;
        draft = next;
    }
    function move(element, x, y) {
        const position = copy(draft[element]);
        position.offsetX = x;
        position.offsetY = y;
        change(element, position);
    }
    function setAnchor(value) {
        const position = copy(draft[selectedElement]);
        position.anchor = value;
        change(selectedElement, position);
    }
    function save() {
        if (!editable || !draftDirty || layoutError) return;
        saving = true;
        configuration.setLockLoginSettings(copy(draft), draftRevision);
        if (!configuration.busy) { observe(); saving = false; }
    }
    function refreshPreview() {
        previewToken = 0;
        previewUrl = "";
        previewPath = "";
        if (!active || publishedPreview || !wallpaperRuntime || !configuration.wallpaperSupported) return;
        const saved = configuration.wallpaperSettings;
        if (!saved.enabled || !saved.default) return;
        const assignment = saved.default;
        // The preview represents the default assignment, not an arbitrary output.
        // A rotation's accepted path is only valid for the exact saved revision.
        if (assignment.mode === "rotation") {
            if (wallpaperRuntime.revisionToken === configuration.revisionToken) {
                const state = (wallpaperRuntime.rotations || []).find(item => item.name === "");
                if (state && ["ready", "paused"].includes(state.status)) previewPath = state.path || "";
            }
        } else previewPath = assignment.mode === "appearance"
            ? ShellTheme.isLight ? assignment.lightPath : assignment.darkPath : assignment.path;
        if (previewPath) previewToken = wallpaperRuntime.validateImage(previewPath);
    }
    Component.onCompleted: { observe(); refreshPreview(); }
    onSupportedChanged: observe()
    onActiveChanged: { if (active && runtime) runtime.refresh(); refreshPreview(); }
    onPreviewModeChanged: refreshPreview()
    Connections {
        target: root.configuration
        function onLockLoginSettingsChanged() { root.observe(); }
        function onRevisionChanged() { root.observe(); root.refreshPreview(); }
        function onWallpaperSettingsChanged() { root.refreshPreview(); }
        function onLockLoginMutationFinished(success, revision) {
            if (success) root.observe();
            root.saving = false;
        }
        function onBusyChanged() {
            if (!root.configuration.busy) { root.observe(); root.saving = false; }
        }
    }
    Connections {
        target: root.wallpaperRuntime
        function onValidationFinished(token, path, valid, message) {
            if (token === root.previewToken && path === root.previewPath && root.active)
                root.previewUrl = valid ? root.wallpaperRuntime.previewUrl(path) : "";
        }
        function onChanged() { root.refreshPreview(); }
    }
    Connections { target: ShellTheme; function onEffectiveModeChanged() { root.refreshPreview(); } }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: root.width < 560 ? 16 : SettingsMetrics.pageInset
        anchors.topMargin: root.width < 560 ? 16 : SettingsMetrics.pageTop
        spacing: 10
        RowLayout {
            Layout.fillWidth: true
            Label {
                Layout.fillWidth: true
                text: qsTr("Lock & Login")
                color: ShellTheme.onBackground
                font.pixelSize: root.width < 560 ? 23 : SettingsMetrics.titleSize
                font.weight: SettingsMetrics.titleWeight
                Accessible.role: Accessible.Heading
            }
            ShellButton {
                objectName: "lockNowButton"
                text: qsTr("Lock now")
                Layout.minimumHeight: 44
                enabled: !root.runtime.requestPending && !["starting", "running"].includes(root.runtime.runtimeStatus)
                onClicked: root.runtime.requestLock()
            }
        }
        Frame {
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(286, Math.max(146, root.height * 0.36))
            padding: 8
            background: SettingsSectionBackground {}
            contentItem: ColumnLayout {
                spacing: 4
                RowLayout {
                    Layout.fillWidth: true
                    Label {
                        Layout.fillWidth: true
                        text: root.publishedPreview ? qsTr("Published login")
                            : root.draftDirty ? qsTr("Unsaved preview") : qsTr("Saved appearance")
                        color: ShellTheme.onSurfaceMuted
                        elide: Text.ElideRight
                    }
                    ShellComboBox {
                        objectName: "lockPreviewMode"
                        Layout.minimumHeight: 44
                        model: [qsTr("Lock"), qsTr("Login draft"), qsTr("Published login")]
                        currentIndex: root.publishedPreview ? 2 : root.previewMode === "login" ? 1 : 0
                        Accessible.name: qsTr("Preview lock, login draft or published login")
                        onActivated: root.previewMode = ["lock", "login", "published"][currentIndex]
                    }
                }
                LockLoginPreview {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    visible: !root.publishedPreview || root.publicAvailable
                    settings: root.publishedPreview && root.publicProfile ? root.publicProfile.layout : root.draft
                    mode: root.publishedPreview ? "login" : root.previewMode
                    selectedElement: root.selectedElement
                    editable: root.editable && !root.publishedPreview
                    borderWidth: root.publishedPreview && root.publicProfile
                        ? root.publicProfile.borderEnabled ? root.publicProfile.borderWidth : 0 : root.borderWidth
                    cornerRadius: root.publishedPreview && root.publicProfile ? root.publicProfile.cornerRadius : root.configuration.shellBorderRadius
                    wallpaperSource: root.publishedPreview && root.publicProfile ? root.publicProfile.wallpaperSource : root.previewUrl
                    wallpaperFit: root.publishedPreview && root.publicProfile ? root.publicProfile.wallpaperFit
                        : root.configuration.wallpaperSupported && root.configuration.wallpaperSettings.default
                            ? root.configuration.wallpaperSettings.default.fit : "cover"
                    publishedAppearance: root.publishedPreview ? root.publicProfile : null
                    clockRunning: root.active
                    onElementSelected: element => root.selectedElement = element
                    onElementMoved: (element, x, y) => root.move(element, x, y)
                }
                Label {
                    objectName: "publishedLoginPreviewUnavailable"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    visible: root.publishedPreview && !root.publicAvailable
                    text: root.loginRuntime && root.loginRuntime.available
                        ? qsTr("No personal appearance is published. Login uses packaged defaults.")
                        : qsTr("The public login appearance is unavailable. Refresh login status below.")
                    color: ShellTheme.onSurfaceMuted
                    wrapMode: Text.Wrap
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }
        }
        SettingsScrollView {
            id: options
            objectName: "lockLoginOptions"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 100
            clip: true
            contentWidth: availableWidth
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            ColumnLayout {
                width: options.availableWidth
                spacing: SettingsMetrics.sectionGap
                Label {
                    Layout.fillWidth: true
                    text: qsTr("One layout for lock and login. Saved changes apply to your next lock screen. Login uses a separately published public copy; the login draft is personal until shared.")
                    color: ShellTheme.onSurfaceMuted
                    wrapMode: Text.Wrap
                }
                Label {
                    Layout.fillWidth: true
                    visible: root.publishedPreview && root.publicAvailable
                    text: qsTr("Published preview uses a neutral user symbol. Native login resolves the published system icon theme and available fonts; blur and typography can differ slightly.")
                    color: ShellTheme.onSurfaceMuted
                    wrapMode: Text.Wrap
                    font.pixelSize: 12
                }
                Label {
                    objectName: "lockLoginError"
                    Layout.fillWidth: true
                    visible: !root.supported || root.externalChangeWhileEditing || root.layoutError.length > 0 || root.errorText.length > 0
                    text: !root.supported ? qsTr("Lock & Login preferences are unavailable.")
                        : root.externalChangeWhileEditing ? qsTr("This layout changed elsewhere. Your draft is preserved; load the saved layout to continue.")
                        : root.layoutError || root.errorText
                    color: ShellTheme.error
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    Accessible.role: Accessible.AlertMessage
                }
                Label {
                    Layout.fillWidth: true
                    visible: root.runtime.statusText.length > 0 || root.runtime.errorText.length > 0
                    text: root.runtime.errorText || root.runtime.statusText
                    color: root.runtime.errorText ? ShellTheme.error : ShellTheme.onSurfaceMuted
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                }
                ShellSwitchDelegate {
                    id: privacySwitch
                    objectName: "hideLockScreenNotificationsSwitch"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Layout.minimumHeight: 44
                    text: qsTr("Hide notifications on the lock screen")
                    checked: root.lockNotificationsHidden
                    enabled: root.configuration.available && root.configuration.lockNotificationPrivacySupported === true
                        && !root.configuration.busy
                    Accessible.description: privacyHelp.text
                    onClicked: {
                        root.configuration.setHideLockScreenNotifications(checked);
                        checked = Qt.binding(() => root.lockNotificationsHidden);
                    }
                }
                Label {
                    id: privacyHelp
                    Layout.fillWidth: true
                    text: !root.configuration.available ? qsTr("Reconnect the configuration service to change lock screen notifications.")
                        : root.configuration.lockNotificationPrivacySupported !== true ? qsTr("Update the configuration service to change lock screen notifications.")
                        : qsTr("Turn this off to let anyone looking at your Hyprlock screen read the latest active notification.")
                    color: ShellTheme.onSurfaceMuted
                    wrapMode: Text.Wrap
                }
                Label {
                    Layout.fillWidth: true
                    visible: root.configuration.lastErrorOperation === "lock-notification-privacy"
                    text: visible ? root.configuration.lastErrorMessage : ""
                    textFormat: Text.PlainText
                    color: ShellTheme.error
                    wrapMode: Text.Wrap
                }
                IdleLockingCard {
                    id: idleCard
                    Layout.fillWidth: true
                    configuration: root.configuration
                    runtime: root.idleRuntime
                }
                LoginSettingsCard {
                    Layout.fillWidth: true
                    runtime: root.loginRuntime
                    unsavedLayout: root.draftDirty || root.externalChangeWhileEditing || root.saving
                }
                Label { text: qsTr("Element placement"); font.pixelSize: SettingsMetrics.headingSize; color: ShellTheme.onSurface }
                ShellComboBox {
                    objectName: "lockElementChoice"
                    Layout.fillWidth: true
                    Layout.minimumHeight: 44
                    model: [qsTr("Clock"), qsTr("User icon"), qsTr("Authentication field"), qsTr("System controls")]
                    currentIndex: ["clock", "avatar", "authentication", "controls"].indexOf(root.selectedElement)
                    Accessible.name: qsTr("Element to position")
                    onActivated: root.selectedElement = ["clock", "avatar", "authentication", "controls"][currentIndex]
                }
                ShellComboBox {
                    objectName: "lockAnchorChoice"
                    Layout.fillWidth: true
                    Layout.minimumHeight: 44
                    model: root.anchorsList
                    textRole: "label"
                    valueRole: "value"
                    currentIndex: root.anchorsList.findIndex(item => item.value === root.draft[root.selectedElement].anchor)
                    enabled: root.editable
                    Accessible.name: qsTr("Screen anchor")
                    onActivated: root.setAnchor(currentValue)
                }
                RowLayout {
                    Layout.fillWidth: true
                    Label { Layout.fillWidth: true; text: qsTr("Horizontal offset"); color: ShellTheme.onSurface; wrapMode: Text.Wrap }
                    ShellSpinBox {
                        objectName: "lockOffsetX"
                        Layout.minimumHeight: 44
                        Layout.preferredWidth: 150
                        from: -400; to: 400; editable: true
                        value: root.draft[root.selectedElement].offsetX
                        enabled: root.editable
                        Accessible.name: qsTr("Horizontal offset in logical pixels")
                        onValueModified: root.move(root.selectedElement, value, root.draft[root.selectedElement].offsetY)
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    Label { Layout.fillWidth: true; text: qsTr("Vertical offset"); color: ShellTheme.onSurface; wrapMode: Text.Wrap }
                    ShellSpinBox {
                        objectName: "lockOffsetY"
                        Layout.minimumHeight: 44
                        Layout.preferredWidth: 150
                        from: -400; to: 400; editable: true
                        value: root.draft[root.selectedElement].offsetY
                        enabled: root.editable
                        Accessible.name: qsTr("Vertical offset in logical pixels")
                        onValueModified: root.move(root.selectedElement, root.draft[root.selectedElement].offsetX, value)
                    }
                }
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Drag in the preview or use anchors and offsets. Positive offsets move right and down. Positions are checked on a 960 × 540 logical screen; smaller outputs use a safe compact layout. Space beneath the field is reserved for authentication messages.")
                    color: ShellTheme.onSurfaceMuted
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                }
                Label {
                    Layout.fillWidth: true
                    text: qsTr("The controls preview shows placement, not permission to act. Native power actions depend on system policy and require confirmation. Lock-screen volume uses your current audio session; pre-login audio is unavailable.")
                    color: ShellTheme.onSurfaceMuted
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                }
                Label { text: qsTr("Background"); font.pixelSize: SettingsMetrics.headingSize; color: ShellTheme.onSurface }
                RowLayout {
                    Layout.fillWidth: true
                    Label { Layout.fillWidth: true; text: qsTr("Dim wallpaper (%)"); color: ShellTheme.onSurface; wrapMode: Text.Wrap }
                    ShellSpinBox {
                        objectName: "lockBackgroundDim"
                        Layout.minimumHeight: 44
                        Layout.preferredWidth: 150
                        from: 0; to: 80; editable: true
                        value: Math.round(root.draft.backgroundDim * 100)
                        enabled: root.editable
                        Accessible.name: qsTr("Wallpaper dimming percentage")
                        onValueModified: root.change("backgroundDim", value / 100)
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    Label { Layout.fillWidth: true; text: qsTr("Blur passes"); color: ShellTheme.onSurface; wrapMode: Text.Wrap }
                    ShellSpinBox {
                        objectName: "lockBackgroundBlur"
                        Layout.minimumHeight: 44
                        Layout.preferredWidth: 150
                        from: 0; to: 8
                        value: root.draft.backgroundBlur
                        enabled: root.editable
                        Accessible.name: qsTr("Wallpaper blur passes")
                        onValueModified: root.change("backgroundBlur", value)
                    }
                }
                Label {
                    Layout.fillWidth: true
                    text: qsTr("The preview uses your default wallpaper assignment and approximates native blur. Per-display wallpapers are prepared when locking. An unavailable image uses an opaque theme background.")
                    color: ShellTheme.onSurfaceMuted
                    wrapMode: Text.Wrap
                    font.pixelSize: 12
                }
                Flow {
                    Layout.fillWidth: true
                    spacing: 8
                    ShellButton {
                        objectName: "saveLockLogin"
                        text: qsTr("Save layout")
                        height: 44
                        enabled: root.editable && root.draftDirty && !root.layoutError
                        onClicked: root.save()
                    }
                    ShellButton {
                        objectName: "discardLockLogin"
                        text: root.externalChangeWhileEditing ? qsTr("Load saved") : qsTr("Discard")
                        height: 44
                        visible: root.draftDirty || root.externalChangeWhileEditing
                        enabled: root.supported && !root.configuration.busy
                        onClicked: root.load()
                    }
                    ShellButton {
                        objectName: "resetLockLogin"
                        text: qsTr("Use default layout")
                        height: 44
                        enabled: root.editable
                        onClicked: root.draft = LockLayout.defaults()
                    }
                }
                Label { text: qsTr("Shared with your shell"); color: ShellTheme.onSurface; font.pixelSize: SettingsMetrics.headingSize }
                Repeater {
                    model: [{page: "time", label: qsTr("Time format & seconds")},
                        {page: "colors", label: qsTr("Colors")}, {page: "wallpaper", label: qsTr("Wallpaper")},
                        {page: "appearance", label: qsTr("Font, icons and borders")}]
                    delegate: ShellButton {
                        required property var modelData
                        Layout.fillWidth: true
                        Layout.minimumHeight: 44
                        text: modelData.label
                        onClicked: root.pageRequested(modelData.page)
                    }
                }
                Item { Layout.preferredHeight: 8 }
            }
        }
    }
}
