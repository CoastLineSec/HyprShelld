pragma ComponentBehavior: Bound

import QtQuick
import HyprShelld.UI

Item {
    id: root

    property var preview: ({})
    readonly property bool available: !preview?.error && !!preview?.keys && Object.keys(preview.keys).length > 0
    readonly property int gap: keyboard.width < 480 ? 2 : 4
    readonly property int inset: gap * 2
    readonly property real pitch: (keyboard.width - 2 * inset + gap) / 15
    readonly property int rowHeight: Math.max(20, Math.round(pitch * 0.91))

    LayoutMirroring.enabled: false
    LayoutMirroring.childrenInherit: true
    implicitWidth: 560
    implicitHeight: available ? rowHeight * 5 - gap + 2 * inset : message.implicitHeight + 22
    Accessible.role: Accessible.Grouping
    Accessible.name: qsTr("Keyboard preview for %1").arg(root.preview?.name || qsTr("selected layout"))
    Accessible.description: qsTr("Typing keys only. The accent color shows symbols typed with Shift.")

    // XKB names describe positions. Use the same 15-unit typing area for
    // every layout so characters can be compared without moving the keys.
    readonly property var positions: {
        const result = [];
        function place(row, x, units, code, label = "") {
            result.push({row, x, units, code, label});
        }
        function series(row, start, prefix, count) {
            for (let i = 1; i <= count; ++i)
                place(row, start + i - 1, 1, prefix + String(i).padStart(2, "0"));
        }
        place(0, 0, 1, "TLDE");
        series(0, 1, "AE", 12);
        place(0, 13, 2, "BKSP", "⌫");
        place(1, 0, 1.5, "TAB", "⇥");
        series(1, 1.5, "AD", 12);
        place(1, 13.5, 1.5, "BKSL");
        place(2, 0, 1.75, "CAPS", "⇪");
        series(2, 1.75, "AC", 11);
        place(2, 12.75, 2.25, "RTRN", "↵");
        place(3, 0, 1.25, "LFSH", "⇧");
        place(3, 1.25, 1, "LSGT");
        series(3, 2.25, "AB", 10);
        place(3, 12.25, 2.75, "RTSH", "⇧");
        place(4, 0, 1.25, "LCTL", "Ctrl");
        place(4, 1.25, 1.25, "LWIN", "Super");
        place(4, 2.5, 1.25, "LALT", "Alt");
        place(4, 3.75, 6.25, "SPCE");
        place(4, 10, 1.25, "RALT", "AltGr");
        place(4, 11.25, 1.25, "RWIN", "Super");
        place(4, 12.5, 1.25, "MENU", "☰");
        place(4, 13.75, 1.25, "RCTL", "Ctrl");
        return result;
    }

    Rectangle {
        id: keyboard
        anchors.horizontalCenter: parent.horizontalCenter
        width: Math.min(root.width, 780)
        height: root.implicitHeight
        radius: ControlMetrics.fieldRadius
        color: ShellTheme.well
        visible: root.available

        Repeater {
            model: root.available ? root.positions : []
            delegate: Rectangle {
                id: cap

                required property var modelData
                readonly property string code: modelData.code
                readonly property var symbols: root.preview?.keys?.[code]
                readonly property string base: symbols?.base ?? ""
                readonly property string shift: symbols?.shift ?? ""
                readonly property bool letter: shift !== base && shift === base.toUpperCase()
                readonly property bool paired: !!shift && shift !== base && !letter
                readonly property bool modifier: !!modelData.label
                readonly property bool shiftKey: code === "LFSH" || code === "RTSH"

                objectName: "keyboardPreviewKey-" + code
                x: root.inset + Math.round(modelData.x * root.pitch)
                y: root.inset + modelData.row * root.rowHeight
                width: root.inset + Math.round((modelData.x + modelData.units) * root.pitch) - x - root.gap
                height: root.rowHeight - root.gap
                radius: Math.min(ControlMetrics.fieldRadius, height * 0.18)
                color: shiftKey ? ShellTheme.overlay(ShellTheme.primary, 0.16, ShellTheme.card)
                    : modifier ? ShellTheme.card : ShellTheme.floating
                border.color: SettingsMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.outline
                border.width: SettingsMetrics.highContrast ? 1 : ControlMetrics.borderWidth
                Accessible.role: Accessible.StaticText
                Accessible.name: modifier ? modelData.label : code === "SPCE" ? qsTr("Space")
                    : shift && shift !== base ? qsTr("%1, Shift %2").arg(base).arg(shift) : base

                Text {
                    objectName: "baseLegend"
                    text: cap.modelData.label || (cap.letter ? cap.shift : cap.base)
                    textFormat: Text.PlainText
                    anchors.fill: parent
                    anchors.margins: 1
                    rightPadding: cap.paired ? Math.round(cap.width * 0.14) : 0
                    horizontalAlignment: cap.paired ? Text.AlignRight : Text.AlignHCenter
                    verticalAlignment: cap.paired ? Text.AlignBottom : Text.AlignVCenter
                    color: cap.shiftKey ? ShellTheme.primary : cap.modifier ? ShellTheme.onSurfaceMuted : ShellTheme.onSurface
                    font.family: ShellTheme.fontFamily
                    font.pixelSize: cap.modelData.row === 4 ? 12 : Math.min(17, Math.round(cap.height * 0.5))
                    fontSizeMode: Text.Fit
                    minimumPixelSize: 7
                    Accessible.ignored: true
                }

                Text {
                    objectName: "shiftLegend"
                    visible: cap.paired
                    text: cap.shift
                    textFormat: Text.PlainText
                    anchors.fill: parent
                    anchors.margins: 1
                    leftPadding: Math.round(cap.width * 0.12)
                    horizontalAlignment: Text.AlignLeft
                    color: ShellTheme.primary
                    font.family: ShellTheme.fontFamily
                    font.pixelSize: Math.min(14, Math.round(cap.height * 0.46))
                    fontSizeMode: Text.Fit
                    minimumPixelSize: 7
                    Accessible.ignored: true
                }
            }
        }
    }

    Text {
        id: message
        objectName: "keyboardPreviewMessage"
        anchors.centerIn: parent
        width: Math.max(0, root.width - 16)
        visible: !root.available
        text: root.preview?.error || qsTr("No preview is available for this layout.")
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        horizontalAlignment: Text.AlignHCenter
        font.family: ShellTheme.fontFamily
        font.pixelSize: 13
        color: ShellTheme.onSurfaceMuted
    }
}
