pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Frame {
    id: root
    required property var configuration
    property var desktop: null
    property string draftFont: ""
    property string draftIcons: ""
    property string baseFont: ""
    property string baseIcons: ""
    property string revision: ""
    property bool initialized: false
    property bool conflict: false
    property bool saving: false
    readonly property bool supported: configuration.available && configuration.sharedTypographySupported
    readonly property bool dirty: initialized && (draftFont !== baseFont || draftIcons !== baseIcons)
    readonly property bool editable: supported && !configuration.busy && !saving && !conflict
    readonly property string errorText: configuration.lastErrorOperation === "shared-typography"
        ? configuration.lastErrorMessage : ""
    objectName: "sharedTypographyCard"
    padding: SettingsMetrics.sectionPadding
    background: SettingsSectionBackground {}

    function load() {
        if (!supported) return;
        baseFont = configuration.fontFamily;
        baseIcons = configuration.iconTheme;
        draftFont = baseFont;
        draftIcons = baseIcons;
        revision = configuration.revisionToken;
        conflict = false;
        initialized = true;
    }
    function observe() {
        if (!supported) return;
        if (!initialized || !dirty || (configuration.fontFamily === draftFont && configuration.iconTheme === draftIcons)) {
            load();
        } else if (configuration.fontFamily === baseFont && configuration.iconTheme === baseIcons) {
            revision = configuration.revisionToken;
        } else {
            conflict = true;
        }
    }
    function choiceIndex(choices, value) {
        for (let i = 0; i < choices.length; ++i)
            if (choices[i].value === value) return i;
        return -1;
    }
    function save() {
        if (!editable || !dirty) return;
        saving = true;
        configuration.setSharedTypography(draftFont, draftIcons, revision);
        if (!configuration.busy) { observe(); saving = false; }
    }
    Component.onCompleted: observe()
    onSupportedChanged: observe()
    Connections {
        target: root.configuration
        function onSharedTypographyChanged() { root.observe(); }
        function onRevisionChanged() { root.observe(); }
        function onSharedTypographyMutationFinished(success, revision) {
            if (success) root.observe();
            root.saving = false;
        }
        function onBusyChanged() {
            if (!root.configuration.busy) { root.observe(); root.saving = false; }
        }
    }
    contentItem: ColumnLayout {
        spacing: 14
        Label {
            text: qsTr("Typography & icons")
            color: ShellTheme.onSurface
            font.pixelSize: SettingsMetrics.headingSize
            font.weight: Font.DemiBold
            Accessible.role: Accessible.Heading
        }
        Label {
            Layout.fillWidth: true
            text: qsTr("Applies to HyprShelld, managed Hyprland dialogs, your next lock screen and the login appearance draft.")
            color: ShellTheme.onSurfaceMuted
            wrapMode: Text.Wrap
        }
        Label {
            Layout.fillWidth: true
            visible: !root.supported || root.conflict || root.errorText.length > 0
            text: !root.supported ? qsTr("Shared typography preferences are unavailable.")
                : root.conflict ? qsTr("These preferences changed elsewhere. Load the saved values before continuing.") : root.errorText
            color: root.conflict || root.errorText ? ShellTheme.error : ShellTheme.warning
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
        }
        Label { text: qsTr("Font family"); color: ShellTheme.onSurface }
        ShellComboBox {
            objectName: "sharedFontChoice"
            Layout.fillWidth: true
            Layout.minimumHeight: 44
            model: ShellTheme.identity.fontChoices
            textRole: "label"
            valueRole: "value"
            currentIndex: root.choiceIndex(model, root.draftFont)
            displayText: currentIndex < 0 ? qsTr("Unavailable: %1").arg(root.draftFont) : currentText
            enabled: root.editable
            Accessible.name: qsTr("Shared font family")
            onActivated: root.draftFont = currentValue
        }
        Label { text: qsTr("Icon theme"); color: ShellTheme.onSurface }
        ShellComboBox {
            objectName: "sharedIconChoice"
            Layout.fillWidth: true
            Layout.minimumHeight: 44
            model: ShellTheme.identity.iconChoices
            textRole: "label"
            valueRole: "value"
            currentIndex: root.choiceIndex(model, root.draftIcons)
            displayText: currentIndex < 0 ? qsTr("Unavailable: %1").arg(root.draftIcons) : currentText
            enabled: root.editable
            Accessible.name: qsTr("Shared icon theme")
            onActivated: root.draftIcons = currentValue
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            visible: root.desktop !== null && root.dirty
            Repeater {
                model: parent.visible ? ["folder", "preferences-system", "text-x-generic"] : []
                delegate: Item {
                    required property string modelData
                    required property int index
                    implicitWidth: 26
                    implicitHeight: 26
                    Image {
                        id: icon
                        anchors.fill: parent
                        sourceSize: Qt.size(32, 32)
                        fillMode: Image.PreserveAspectFit
                        source: root.desktop?.themedIcon(parent.modelData, "") ?? ""
                        visible: status === Image.Ready
                    }
                    ShellGlyph {
                        anchors.fill: parent
                        visible: !icon.visible
                        name: ["folder", "settings", "file-text"][parent.index]
                        color: root.desktop?.primary ?? ShellTheme.primary
                    }
                }
            }
            Label {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: qsTr("HyprShelld · Aa 123")
                elide: Text.ElideRight
                font.family: root.desktop?.fontFamily ?? ShellTheme.fontFamily
                font.pixelSize: 19
                color: root.desktop?.colorFor(ShellTheme.effectiveMode, "onSurface") ?? ShellTheme.onSurface
            }
        }
        Label {
            Layout.fillWidth: true
            text: qsTr("Choices come from system-wide fonts and icon themes. Missing assets use the desktop default; your saved choice is retained.")
            color: ShellTheme.onSurfaceMuted
            wrapMode: Text.Wrap
        }
        Flow {
            Layout.fillWidth: true
            spacing: 8
            ShellButton {
                objectName: "saveSharedTypography"
                text: qsTr("Save typography and icons")
                height: 44
                enabled: root.editable && root.dirty
                onClicked: root.save()
            }
            ShellButton {
                text: root.conflict ? qsTr("Load saved") : qsTr("Discard")
                height: 44
                visible: root.dirty || root.conflict
                enabled: root.supported && !root.configuration.busy
                onClicked: root.load()
            }
            ShellButton {
                objectName: "resetSharedTypography"
                text: qsTr("Use desktop defaults")
                height: 44
                enabled: root.editable
                onClicked: { root.draftFont = ""; root.draftIcons = ""; }
            }
        }
    }
}
