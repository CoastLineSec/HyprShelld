pragma ComponentBehavior: Bound

import QtQuick

// Keep the same physical ordering, font sizes and side-bar fallback for
// device widgets. The icon lives in a square sized by the chosen emphasis.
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
    property alias icons: iconHost.data

    readonly property bool showsValue: valueText.length > 0
    readonly property bool valueFirst: showsValue && settings.order === "value-first"
    readonly property bool emphasizeIcon: showsValue && settings.emphasis === "icon"
    readonly property bool emphasizeValue: showsValue && settings.emphasis === "value"
    readonly property real iconSize: !showsValue ? plainIconSize : emphasizeIcon ? 21 : emphasizeValue ? 14 : 17
    readonly property int gap: column ? 1 : 4
    readonly property real labelWidth: Math.ceil(Math.max(reference.advanceWidth, measured.advanceWidth))
    readonly property bool column: showsValue && (settings.layout === "stacked"
        || (vertical && availableWidth < iconSize + labelWidth + 8))
    readonly property bool splitValue: vertical && column
        && (preferLineBreaks ? labelWidth > availableWidth - 2
            : measured.advanceWidth * label.minimumPixelSize / label.font.pixelSize > availableWidth - 2)

    stackAlignment: column ? (settings.stackAlignment ?? "center") : "center"
    horizontalInset: vertical ? 1 : 6
    width: !showsValue ? iconSize : column ? Math.max(iconSize, label.width) : iconSize + gap + label.width
    height: !showsValue ? iconSize : column ? iconSize + gap + label.implicitHeight : Math.max(iconSize, label.implicitHeight)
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
        width: face.iconSize
        height: width
        x: face.column ? face.rowX(width) : face.valueFirst ? face.width - width : 0
        y: face.column ? (face.valueFirst ? face.height - height : 0) : (face.height - height) / 2
    }
    Text {
        id: label
        objectName: face.prefix + "FaceValue"
        visible: face.showsValue
        width: face.vertical ? Math.max(1, Math.min(face.labelWidth, face.availableWidth - 2)) : face.labelWidth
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
