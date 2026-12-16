pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Frame {
    id: root

    required property var service
    required property string personalLocale
    readonly property var options: service.choices
    readonly property bool compact: width < 480
    property string selectedValue: ""
    property string confirmedValue: ""

    // An explicit choice follows its locale identifier across refreshes, even
    // when the installed list changes order or temporarily loses that locale.
    readonly property int selection: {
        if (selectedValue)
            return options.findIndex(option => option.value === selectedValue);
        if (personalLocale) {
            const index = options.findIndex(option => option.region === personalLocale);
            if (index >= 0) return index;
        }
        return service.currentLocale ? options.findIndex(option => service.isCurrent(option.value)) : -1;
    }
    readonly property var choice: selection >= 0 ? options[selection] : null
    readonly property bool current: !!choice && !!service.currentLocale && service.isCurrent(choice.value)

    objectName: "systemTimeLocaleCard"
    implicitWidth: 560
    padding: compact ? Math.min(14, SettingsMetrics.sectionPadding) : SettingsMetrics.sectionPadding
    background: SettingsSectionBackground {}

    Connections {
        target: root.service
        function onApplied() { root.confirmedValue = root.service.currentLocale; }
    }
    onSelectedValueChanged: confirmedValue = ""
    onCurrentChanged: if (!current) confirmedValue = ""

    contentItem: ColumnLayout {
        spacing: 12
        Label {
            Layout.fillWidth: true
            text: qsTr("System date and time format")
            color: ShellTheme.onSurface
            font.pixelSize: SettingsMetrics.headingSize
            font.weight: Font.DemiBold
            wrapMode: Text.Wrap
            Accessible.role: Accessible.Heading
        }
        Label {
            Layout.fillWidth: true
            text: qsTr("Set the default for all users. This leaves your 12-hour or 24-hour choice unchanged. Apps can use their own format.")
            color: ShellTheme.onSurfaceMuted
            font.pixelSize: 13
            wrapMode: Text.Wrap
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            Label {
                objectName: "systemTimeLocaleCurrent"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: {
                    if (root.service.busy) return qsTr("Checking the system format…");
                    if (!root.service.ready) return qsTr("System format unavailable");
                    if (!root.service.currentLocale) return qsTr("No system format set");
                    return root.service.inherited
                        ? qsTr("Follows system language · %1").arg(root.service.currentLocale)
                        : qsTr("Current default · %1").arg(root.service.currentLocale);
                }
                textFormat: Text.PlainText
                color: ShellTheme.onSurface
                font.pixelSize: 14
                wrapMode: Text.Wrap
            }
            ShellButton {
                objectName: "systemTimeLocaleRefresh"
                text: qsTr("Refresh")
                implicitHeight: 40
                enabled: !root.service.busy
                Accessible.description: qsTr("Check the system default and installed regional formats.")
                onClicked: {
                    root.confirmedValue = "";
                    root.service.refresh();
                }
            }
        }
        ShellComboBox {
            id: picker
            objectName: "systemTimeLocaleSelector"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            implicitHeight: Math.max(44, implicitContentHeight + 14)
            model: root.options
            textRole: "label"
            valueRole: "value"
            currentIndex: root.selection
            onModelChanged: currentIndex = Qt.binding(() => root.selection)
            displayText: root.choice ? root.choice.label : qsTr("Choose an installed region")
            enabled: root.service.ready && !root.service.busy && count > 0
            Accessible.name: qsTr("Installed regional formats")
            onActivated: index => root.selectedValue = root.options[index].value
            contentItem: Label {
                text: picker.displayText
                textFormat: Text.PlainText
                color: picker.enabled ? ShellTheme.onSurface : ShellTheme.onSurfaceDisabled
                verticalAlignment: Text.AlignVCenter
                leftPadding: 8
                rightPadding: 8
                wrapMode: Text.Wrap
            }
            delegate: ShellItemDelegate {
                id: option
                required property var modelData
                required property int index
                width: ListView.view.width
                selectedOption: index === picker.currentIndex
                text: modelData.label
                highlighted: picker.highlightedIndex === index
                contentItem: Label {
                    text: option.text
                    textFormat: Text.PlainText
                    color: ShellTheme.onSurface
                    wrapMode: Text.Wrap
                }
            }
        }
        GridLayout {
            Layout.fillWidth: true
            columns: root.compact ? 1 : 2
            columnSpacing: 16
            rowSpacing: 12
            Label {
                objectName: "systemTimeLocalePreview"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: root.choice ? qsTr("Example · %1").arg(root.choice.example) : ""
                textFormat: Text.PlainText
                visible: text.length > 0
                font.pixelSize: 18
                font.weight: Font.Medium
                color: ShellTheme.primary
                wrapMode: Text.Wrap
                Accessible.name: qsTr("Example date and time · %1").arg(text)
            }
            ShellButton {
                objectName: "systemTimeLocaleApply"
                Layout.fillWidth: root.compact
                text: qsTr("Use as system default")
                implicitHeight: 44
                highlighted: enabled
                palette.dark: ShellTheme.primary
                palette.brightText: ShellTheme.primaryForeground
                palette.highlight: ShellTheme.onSurface
                enabled: picker.enabled && !!root.choice && !root.current
                Accessible.description: qsTr("Apply the selected date and time format for all users.")
                onClicked: {
                    root.confirmedValue = "";
                    root.service.apply(root.choice.value);
                }
            }
        }
        Label {
            objectName: "systemTimeLocaleNotice"
            Layout.fillWidth: true
            text: {
                if (!root.service.ready || root.service.busy || root.service.errorText) return "";
                if (!root.options.length) return qsTr("No supported regional formats are installed.");
                if (root.selectedValue && !root.choice) return qsTr("That format is no longer installed. Choose another region.");
                if (root.confirmedValue && root.confirmedValue === root.service.currentLocale && root.current)
                    return qsTr("System default updated. Some apps use the new format the next time you sign in.");
                return "";
            }
            visible: text.length > 0
            color: root.current ? ShellTheme.success : ShellTheme.onSurfaceMuted
            font.pixelSize: 13
            wrapMode: Text.Wrap
        }
        Label {
            objectName: "systemTimeLocaleError"
            Layout.fillWidth: true
            text: root.service.errorText
            textFormat: Text.PlainText
            visible: text.length > 0
            color: ShellTheme.error
            wrapMode: Text.Wrap
            Accessible.role: Accessible.AlertMessage
        }
    }
}
