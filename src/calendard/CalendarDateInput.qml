pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import HyprShelld.UI

FocusScope {
    id: root
    property string value: "2026-01-01"
    property string accessibleLabel: qsTr("Date")
    readonly property bool acceptableInput: !year.activeFocus || (year.contentItem as TextInput)?.acceptableInput === true
    readonly property var regionalLocale: Qt.locale(ShellTime.localeName)
    readonly property var parts: value.split("-").map(Number)
    readonly property int daysInMonth: {
        const date = new Date(2000, 0, 1, 12);
        date.setFullYear(parts[0], parts[1], 0);
        return date.getDate();
    }
    readonly property var monthNames: {
        return Array.from({length: 12}, (_, index) => regionalLocale.standaloneMonthName(index, Locale.LongFormat));
    }
    signal edited(string value)
    implicitHeight: fields.implicitHeight
    implicitWidth: 280

    function select(year, month, day) {
        const limit = new Date(2000, 0, 1, 12);
        limit.setFullYear(year, month, 0);
        edited(String(year).padStart(4, "0") + "-" + String(month).padStart(2, "0")
            + "-" + String(Math.min(day, limit.getDate())).padStart(2, "0"));
    }

    RowLayout {
        id: fields
        anchors.fill: parent
        spacing: ControlMetrics.precise ? 4 : ControlMetrics.fluid ? 8 : 6
        ShellComboBox {
            objectName: root.objectName + "Month"
            Layout.fillWidth: true
            Layout.minimumWidth: 96
            implicitHeight: 44
            model: root.monthNames
            currentIndex: root.parts[1] - 1
            onModelChanged: currentIndex = Qt.binding(() => root.parts[1] - 1)
            Accessible.name: root.accessibleLabel + qsTr(" · Month")
            onActivated: root.select(root.parts[0], currentIndex + 1, root.parts[2])
        }
        ShellComboBox {
            objectName: root.objectName + "Day"
            Layout.preferredWidth: 66
            implicitHeight: 44
            model: Array.from({length: root.daysInMonth}, (_, index) => Number(index + 1).toLocaleString(root.regionalLocale, "f", 0))
            currentIndex: root.parts[2] - 1
            onModelChanged: currentIndex = Qt.binding(() => root.parts[2] - 1)
            Accessible.name: root.accessibleLabel + qsTr(" · Day")
            onActivated: root.select(root.parts[0], root.parts[1], currentIndex + 1)
        }
        ShellSpinBox {
            id: year
            objectName: root.objectName + "Year"
            Layout.preferredWidth: 116
            implicitHeight: 44
            from: 1900
            to: 9999
            value: root.parts[0]
            editable: true
            live: activeFocus
            locale: root.regionalLocale
            textFromValue: (value, locale) => ShellTime.formatter.localizedNumber(value, 1)
            valueFromText: (text, locale) => {
                const typed = Number.fromLocaleString(locale, text);
                return typed >= from && typed <= to ? typed : root.parts[0];
            }
            Accessible.name: root.accessibleLabel + qsTr(" · Year")
            // Ctrl+Return can save before focus leaves a typed year.
            onValueChanged: if (activeFocus && root.parts[0] !== value)
                root.select(value, root.parts[1], root.parts[2])
            onValueModified: if (root.parts[0] !== value)
                root.select(value, root.parts[1], root.parts[2])
        }
    }
}
