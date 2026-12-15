pragma ComponentBehavior: Bound

import QtQuick

// Keep the same physical ordering, font sizes and side-bar fallback for
// device widgets. Graphs can supply a rectangular image in the icon slot.
BarWidgetFace {
    id: face

    required property var settings
    required property bool vertical
    required property real availableWidth
    required property real availableHeight
    required property real plainIconSize
    required property string prefix
    required property string valueText
    required property string referenceText
    property string narrowText: valueText
    property bool preferLineBreaks: false
    property color valueColor: ShellTheme.onSurface
    property real graphicWidth: iconSize
    property real graphicHeight: iconSize
    property bool forceStack: false
    property bool compactRow: false
    property alias icons: iconHost.data

    readonly property bool showsValue: valueText.length > 0
    readonly property bool valueFirst: showsValue && settings.order === "value-first"
    readonly property bool emphasizeIcon: showsValue && settings.emphasis === "icon"
    readonly property bool emphasizeValue: showsValue && settings.emphasis === "value"
    readonly property real iconSize: !showsValue ? plainIconSize : emphasizeIcon ? 21 : emphasizeValue ? 14 : 17
    readonly property int gap: column ? 1 : 4
    readonly property real labelWidth: Math.ceil(Math.max(reference.advanceWidth, measured.advanceWidth))
    readonly property real labelHeight: label.implicitHeight
    readonly property bool column: showsValue && !compactRow && (forceStack || settings.layout === "stacked"
        || (vertical && availableWidth < graphicWidth + labelWidth + 8))
    readonly property bool splitValue: vertical && column
        && (preferLineBreaks ? labelWidth > availableWidth - 2
            : measured.advanceWidth * label.minimumPixelSize / label.font.pixelSize > availableWidth - 2)

    stackAlignment: column ? (settings.stackAlignment ?? "center") : "center"
    horizontalInset: vertical ? 1 : 6
    width: !showsValue ? graphicWidth : column ? Math.max(graphicWidth, label.width) : graphicWidth + gap + label.width
    height: !showsValue ? graphicHeight : column ? graphicHeight + gap + label.implicitHeight : Math.max(graphicHeight, label.implicitHeight)
    scale: !vertical && height > 0 ? Math.min(1, availableHeight / height) : 1

    TextMetrics {
        id: reference
        font: label.font
        text: face.referenceText
    }
    TextMetrics {
        id: measured
        font: label.font
        text: face.valueText
    }
    Item {
        id: iconHost
        objectName: face.prefix + "FaceIcon"
        width: face.graphicWidth
        height: face.graphicHeight
        x: face.column ? face.rowX(width) : face.valueFirst ? face.width - width : 0
        y: face.column ? (face.valueFirst ? face.height - height : 0) : (face.height - height) / 2
    }
    Text {
        id: label
        objectName: face.prefix + "FaceValue"
        visible: face.showsValue
        width: face.compactRow ? Math.max(1, face.availableWidth - face.graphicWidth - face.gap - 2)
            : face.vertical ? Math.max(1, Math.min(face.labelWidth, face.availableWidth - 2)) : face.labelWidth
        x: face.column ? face.rowX(width) : face.valueFirst ? 0 : face.width - width
        y: face.column ? (face.valueFirst ? 0 : face.height - height) : (face.height - height) / 2
        text: face.splitValue ? face.narrowText : face.valueText
        textFormat: Text.PlainText
        font.family: ShellTheme.fontFamily
        font.pixelSize: face.emphasizeValue ? 16 : face.emphasizeIcon ? 11 : 14
        font.weight: face.emphasizeValue ? Font.DemiBold : Font.Medium
        font.features: ({"tnum": 1})
        fontSizeMode: Text.HorizontalFit
        minimumPixelSize: 7
        horizontalAlignment: face.textAlignment
        verticalAlignment: Text.AlignVCenter
        color: face.valueColor
        Accessible.ignored: true
    }
}
