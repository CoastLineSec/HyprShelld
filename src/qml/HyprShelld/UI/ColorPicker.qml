pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellDialog {
    font.family: ShellTheme.fontFamily
    id: root

    property color initialColor: "#808080"
    property bool allowAlpha: true
    property var recentColors: []
    property string errorMessage: ""
    property bool screenPickingAvailable: true
    property real frameWidth: 1
    property color frameColor: ShellTheme.outline
    readonly property real renderedFrameWidth: Number.isFinite(frameWidth) ? Math.max(0, frameWidth) : 0
    readonly property real outerCornerRadius: 18 + renderedFrameWidth
    property int layoutDirection: Application.layoutDirection
    readonly property color draftColor: editor.color
    readonly property bool colorValid: editor.valid
    readonly property alias model: editor

    property bool sessionActive: false
    property bool sampling: false
    property bool sampleRequestPending: false
    property bool committed: false

    signal colorAccepted(color color)
    signal copyRequested(string text, color color)
    signal screenPickRequested()

    function begin(color) {
        root.initialColor = color;
        root.errorMessage = "";
        root.sampling = false;
        root.sampleRequestPending = false;
        root.committed = false;
        root.sessionActive = true;
        editor.begin(color, root.allowAlpha);
        root.open();
    }

    function resume() {
        root.sampling = false;
        root.open();
    }

    function applySample(color) {
        editor.setColor(color);
        root.errorMessage = "";
        root.resume();
    }

    function copyCurrent(format) {
        if (editor.valid)
            root.copyRequested(editor.formatted(format), editor.color);
    }

    function revealFocus(item) {
        root.revealItem(item, true);
    }

    function revealItem(item, requireFocus) {
        Qt.callLater(() => {
            if (!root || !item || !root.opened || (requireFocus && !item.activeFocus))
                return;
            // Wrapped swatches change the column height during polish. Resolve
            // that local layout before calculating a focused control's bounds.
            contentColumn.ensurePolished();
            recentSwatches.forceLayout();
            standardSwatches.forceLayout();
            contentColumn.ensurePolished();
            const view = scroll.contentItem;
            view.ensurePolished();
            const y = item.mapToItem(view.contentItem, 0, 0).y;
            if (y < view.contentY)
                view.contentY = Math.max(0, y - 6);
            else if (y + item.height > view.contentY + view.height)
                view.contentY = Math.min(view.contentHeight - view.height, y + item.height - view.height + 6);
        });
    }

    objectName: "colorPicker"
    title: qsTr("Choose a color")
    modal: true
    focus: true
    popupType: Popup.Item
    width: Math.min(482 + 2 * renderedFrameWidth, Math.max(280, parent ? parent.width - 24 : 484))
    height: Math.min(748 + 2 * renderedFrameWidth, Math.max(300, parent ? parent.height - 24 : 750))
    padding: 17 + renderedFrameWidth
    topPadding: 17
    bottomPadding: 17
    x: parent ? (parent.width - width) / 2 : 0
    y: parent ? (parent.height - height) / 2 : 0
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    palette.window: ShellTheme.floating
    palette.windowText: ShellTheme.onSurface
    palette.base: ShellTheme.card
    palette.alternateBase: ShellTheme.floating
    palette.text: ShellTheme.onSurface
    palette.button: ShellTheme.card
    palette.buttonText: ShellTheme.onSurface
    palette.highlight: ShellTheme.primary
    palette.highlightedText: ShellTheme.primaryForeground
    palette.placeholderText: ShellTheme.onSurfaceMuted
    palette.light: ShellTheme.floating
    palette.midlight: ShellTheme.track
    palette.mid: ShellTheme.outline
    palette.dark: ShellTheme.outlineStrong
    palette.shadow: ShellTheme.shadow
    palette.disabled.text: ShellTheme.onSurfaceDisabled
    palette.disabled.buttonText: ShellTheme.onSurfaceDisabled

    onAboutToShow: {
        if (!root.sessionActive) {
            root.committed = false;
            root.sampling = false;
            root.sessionActive = true;
            editor.begin(root.initialColor, root.allowAlpha);
        }
    }
    onOpened: {
        Qt.callLater(() => {
            if (root && root.opened) {
                plane.forceActiveFocus(Qt.PopupFocusReason);
                if (root.errorMessage.length > 0)
                    root.revealItem(validation, false);
            }
        });
    }
    onErrorMessageChanged: {
        if (root.errorMessage.length > 0)
            root.revealItem(validation, false);
    }
    onAccepted: {
        if (editor.valid && !root.committed) {
            root.committed = true;
            root.colorAccepted(editor.color);
        }
    }
    onClosed: {
        if (root.sampling) {
            if (root.sampleRequestPending) {
                root.sampleRequestPending = false;
                root.screenPickRequested();
            }
        } else {
            root.sessionActive = false;
            if (!root.committed)
                editor.begin(root.initialColor, root.allowAlpha);
        }
    }

    ColorPickerModel { id: editor }

    header: Label {
        font.family: ShellTheme.fontFamily
        text: root.title
        color: ShellTheme.onSurface
        font.pixelSize: 20
        font.weight: Font.DemiBold
        wrapMode: Text.Wrap
        leftPadding: root.padding
        rightPadding: root.padding
        topPadding: root.padding
        bottomPadding: 6
        textFormat: Text.PlainText
        Accessible.role: Accessible.Heading
        LayoutMirroring.enabled: root.layoutDirection === Qt.RightToLeft
    }

    background: Rectangle {
        color: ShellTheme.floating
        radius: root.outerCornerRadius
        border.width: root.renderedFrameWidth
        border.color: root.frameColor
    }

    component Checkerboard: Canvas {
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        onPaint: {
            const context = getContext("2d");
            context.clearRect(0, 0, width, height);
            for (let row = 0; row < height / 8; ++row) {
                for (let column = 0; column < width / 8; ++column) {
                    context.fillStyle = (row + column) % 2 ? "#ababab" : "#ededed";
                    context.fillRect(column * 8, row * 8, 8, 8);
                }
            }
        }
    }

    component SwatchButton: AbstractButton {
        id: swatch
        required property color swatchColor
        implicitWidth: 44
        implicitHeight: 44
        focusPolicy: Qt.StrongFocus
        hoverEnabled: true
        Accessible.role: Accessible.Button
        Accessible.name: qsTr("Choose %1").arg(String(swatchColor))
        Accessible.onPressAction: clicked()
        onClicked: editor.setColor(swatchColor)
        onActiveFocusChanged: { if (activeFocus) root.revealFocus(swatch); }
        background: Rectangle {
            radius: Math.min(10, ControlMetrics.menuRadius)
            color: "transparent"
            border.width: swatch.activeFocus ? 2
                : ControlMetrics.precise && swatch.hovered ? 1 : 0
            border.color: ShellTheme.primary
        }
        contentItem: Item {
            Checkerboard { anchors.fill: parent; anchors.margins: 6 }
            Rectangle {
                anchors.fill: parent
                anchors.margins: 5
                color: swatch.swatchColor
                radius: Math.min(6, ControlMetrics.radius(height))
                border.width: 1
                border.color: ShellTheme.outline
            }
        }
    }

    contentItem: ScrollView {
        font.family: ShellTheme.fontFamily
        id: scroll
        objectName: "colorPickerScroll"
        clip: true
        contentWidth: availableWidth
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        LayoutMirroring.enabled: root.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            id: contentColumn
            width: scroll.availableWidth
            spacing: 12

            RowLayout {
                Layout.fillWidth: true
                spacing: 10
                Item {
                    Layout.preferredWidth: 64
                    Layout.preferredHeight: 44
                    Checkerboard { anchors.fill: parent }
                    Rectangle {
                        anchors.fill: parent
                        color: editor.color
                        border.color: ShellTheme.outline
                    }
                    Accessible.role: Accessible.StaticText
                    Accessible.name: qsTr("Selected color %1").arg(editor.formatted("hex"))
                }
                Label {
                    font.family: ShellTheme.fontFamily
                    Layout.fillWidth: true
                    text: qsTr("Preview only until you choose Use color.")
                    wrapMode: Text.Wrap
                    color: ShellTheme.onSurfaceMuted
                    textFormat: Text.PlainText
                }
            }

            Item {
                id: plane
                objectName: "colorPickerSvPlane"
                Layout.fillWidth: true
                Layout.preferredHeight: 172
                activeFocusOnTab: true
                Accessible.role: Accessible.Grouping
                Accessible.name: qsTr("Saturation and brightness")
                Accessible.description: qsTr("Left and right adjust saturation. Up and down adjust brightness. Saturation %1%, brightness %2%.")
                    .arg(Math.round(editor.saturation * 100)).arg(Math.round(editor.value * 100))
                LayoutMirroring.enabled: false
                LayoutMirroring.childrenInherit: true
                onActiveFocusChanged: { if (activeFocus) root.revealFocus(plane); }

                function updateAt(x, y) {
                    editor.setHsv(editor.hue, Math.max(0, Math.min(1, x / width)),
                        Math.max(0, Math.min(1, 1 - y / height)));
                }
                Keys.onPressed: event => {
                    const step = event.modifiers & Qt.ShiftModifier ? 0.1 : 0.01;
                    let s = editor.saturation;
                    let v = editor.value;
                    if (event.key === Qt.Key_Left) s -= step;
                    else if (event.key === Qt.Key_Right) s += step;
                    else if (event.key === Qt.Key_Up) v += step;
                    else if (event.key === Qt.Key_Down) v -= step;
                    else return;
                    editor.setHsv(editor.hue, Math.max(0, Math.min(1, s)), Math.max(0, Math.min(1, v)));
                    event.accepted = true;
                }
                Rectangle { anchors.fill: parent; color: Qt.hsva(editor.hue / 360, 1, 1, 1) }
                Rectangle {
                    anchors.fill: parent
                    gradient: Gradient {
                        orientation: Gradient.Horizontal
                        GradientStop { position: 0; color: "white" }
                        GradientStop { position: 1; color: "transparent" }
                    }
                }
                Rectangle {
                    anchors.fill: parent
                    gradient: Gradient {
                        GradientStop { position: 0; color: "transparent" }
                        GradientStop { position: 1; color: "black" }
                    }
                }
                Rectangle {
                    anchors.fill: parent
                    color: "transparent"
                    border.width: plane.activeFocus ? 3 : 1
                    border.color: plane.activeFocus ? ShellTheme.primary : ShellTheme.outline
                }
                Rectangle {
                    x: Math.max(0, Math.min(plane.width - width, editor.saturation * plane.width - width / 2))
                    y: Math.max(0, Math.min(plane.height - height, (1 - editor.value) * plane.height - height / 2))
                    width: 14
                    height: 14
                    radius: 7
                    color: "transparent"
                    border.width: 2
                    border.color: "white"
                    Rectangle { anchors.fill: parent; anchors.margins: -1; radius: 8; color: "transparent"; border.color: "#88000000" }
                }
                MouseArea {
                    anchors.fill: parent
                    onPressed: mouse => {
                        plane.forceActiveFocus(Qt.MouseFocusReason);
                        plane.updateAt(mouse.x, mouse.y);
                    }
                    onPositionChanged: mouse => { if (pressed) plane.updateAt(mouse.x, mouse.y); }
                }
            }

            Label { font.family: ShellTheme.fontFamily; text: qsTr("Hue"); color: ShellTheme.onSurface }
            ShellSlider {
                id: hueSlider
                objectName: "colorPickerHue"
                Layout.fillWidth: true
                Layout.preferredHeight: 44
                from: 0
                to: 360
                stepSize: 1
                value: editor.hue
                Accessible.name: qsTr("Hue, degrees")
                onMoved: editor.setHsv(value, editor.saturation, editor.value)
                onActiveFocusChanged: { if (activeFocus) root.revealFocus(hueSlider); }
                background: Rectangle {
                    x: hueSlider.leftPadding
                    y: (hueSlider.height - height) / 2
                    width: hueSlider.availableWidth
                    height: 12
                    radius: ControlMetrics.radius(height)
                    gradient: Gradient {
                        orientation: Gradient.Horizontal
                        GradientStop { position: 0; color: "#ff0000" }
                        GradientStop { position: 1 / 6; color: "#ffff00" }
                        GradientStop { position: 2 / 6; color: "#00ff00" }
                        GradientStop { position: 3 / 6; color: "#00ffff" }
                        GradientStop { position: 4 / 6; color: "#0000ff" }
                        GradientStop { position: 5 / 6; color: "#ff00ff" }
                        GradientStop { position: 1; color: "#ff0000" }
                    }
                }
                LayoutMirroring.enabled: false
            }

            Label { font.family: ShellTheme.fontFamily; visible: root.allowAlpha; text: qsTr("Opacity: %1%").arg(Math.round(editor.alpha * 100)); color: ShellTheme.onSurface }
            ShellSlider {
                id: alphaSlider
                objectName: "colorPickerAlpha"
                visible: root.allowAlpha
                Layout.fillWidth: true
                Layout.preferredHeight: 44
                from: 0
                to: 1
                stepSize: 0.01
                value: editor.alpha
                Accessible.name: qsTr("Opacity")
                onMoved: editor.setAlpha(value)
                onActiveFocusChanged: { if (activeFocus) root.revealFocus(alphaSlider); }
                background: Item {
                    x: alphaSlider.leftPadding
                    y: (alphaSlider.height - height) / 2
                    width: alphaSlider.availableWidth
                    height: 12
                    Checkerboard { anchors.fill: parent }
                    Rectangle {
                        anchors.fill: parent
                        gradient: Gradient {
                            orientation: Gradient.Horizontal
                            GradientStop { position: 0; color: Qt.rgba(editor.color.r, editor.color.g, editor.color.b, 0) }
                            GradientStop { position: 1; color: Qt.rgba(editor.color.r, editor.color.g, editor.color.b, 1) }
                        }
                    }
                }
                LayoutMirroring.enabled: false
            }

            RowLayout {
                Layout.fillWidth: true
                ShellComboBox {
                    font.family: ShellTheme.fontFamily
                    id: formatSelector
                    objectName: "colorPickerFormat"
                    Layout.fillWidth: true
                    Layout.minimumHeight: 44
                    model: ["HEX", "RGB", "HSL", "HSV"]
                    currentIndex: ["hex", "rgb", "hsl", "hsv"].indexOf(editor.format)
                    Accessible.name: qsTr("Color format")
                    onActivated: editor.format = String(currentText).toLowerCase()
                    onActiveFocusChanged: { if (activeFocus) root.revealFocus(formatSelector); }
                }
                ShellButton {
                    font.family: ShellTheme.fontFamily
                    id: copyButton
                    objectName: "colorPickerCopy"
                    Layout.minimumHeight: 44
                    text: qsTr("Copy")
                    enabled: editor.valid
                    Accessible.name: qsTr("Copy selected color")
                    onClicked: root.copyCurrent(editor.format)
                    onActiveFocusChanged: { if (activeFocus) root.revealFocus(copyButton); }
                }
            }
            ShellTextField {
                font.family: ShellTheme.fontFamily
                id: valueField
                objectName: "colorPickerValue"
                Layout.fillWidth: true
                Layout.minimumHeight: 44
                text: editor.text
                maximumLength: 160
                selectByMouse: true
                color: ShellTheme.onSurface
                Accessible.name: qsTr("Color value in %1 format").arg(formatSelector.currentText)
                Accessible.description: editor.format === "hex" && root.allowAlpha
                    ? qsTr("Eight-digit HEX uses red, green, blue, then opacity: RRGGBBAA.") : editor.errorMessage
                onTextEdited: editor.text = text
                onActiveFocusChanged: { if (activeFocus) root.revealFocus(valueField); }
                Keys.onReturnPressed: { if (editor.valid) root.accept(); }
                Keys.onEnterPressed: { if (editor.valid) root.accept(); }
                LayoutMirroring.enabled: false
            }
            Label {
                font.family: ShellTheme.fontFamily
                id: validation
                objectName: "colorPickerValidation"
                visible: !editor.valid || root.errorMessage.length > 0
                Layout.fillWidth: true
                text: editor.valid ? root.errorMessage : editor.errorMessage
                color: ShellTheme.error
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
            ShellButton {
                font.family: ShellTheme.fontFamily
                id: screenButton
                objectName: "colorPickerScreen"
                Layout.fillWidth: true
                Layout.minimumHeight: 44
                text: qsTr("Pick from screen")
                enabled: root.screenPickingAvailable
                onActiveFocusChanged: { if (activeFocus) root.revealFocus(screenButton); }
                onClicked: {
                    root.sampling = true;
                    root.sampleRequestPending = true;
                    root.close();
                }
            }

            Label { font.family: ShellTheme.fontFamily; visible: root.recentColors.length > 0; text: qsTr("Recent colors"); color: ShellTheme.onSurface }
            Flow {
                id: recentSwatches
                Layout.fillWidth: true
                objectName: "colorPickerRecents"
                visible: root.recentColors.length > 0
                Repeater {
                    model: root.recentColors.slice(0, 5)
                    SwatchButton {
                        required property var modelData
                        required property int index
                        objectName: "colorPickerRecent-" + index
                        swatchColor: modelData
                    }
                }
            }
            Label { font.family: ShellTheme.fontFamily; text: qsTr("Standard colors"); color: ShellTheme.onSurface }
            Flow {
                id: standardSwatches
                objectName: "colorPickerSwatches"
                Layout.fillWidth: true
                Repeater {
                    model: editor.standardColors
                    SwatchButton {
                        required property string modelData
                        required property int index
                        objectName: "colorPickerSwatch-" + index
                        swatchColor: modelData
                    }
                }
            }
            Label {
                font.family: ShellTheme.fontFamily
                Layout.fillWidth: true
                text: qsTr("Unprofiled CMYK: %1").arg(editor.cmyk)
                wrapMode: Text.Wrap
                color: ShellTheme.onSurfaceMuted
                textFormat: Text.PlainText
            }
            ShellButton {
                font.family: ShellTheme.fontFamily
                id: copyCmykButton
                objectName: "colorPickerCopyCmyk"
                Layout.minimumHeight: 44
                Layout.fillWidth: true
                enabled: editor.valid
                text: qsTr("Copy unprofiled CMYK")
                onClicked: root.copyCurrent("cmyk")
                onActiveFocusChanged: { if (activeFocus) root.revealFocus(copyCmykButton); }
            }
        }
    }

    footer: DialogButtonBox {
        font.family: ShellTheme.fontFamily
        background: Item {}
        padding: root.padding
        topPadding: 6
        LayoutMirroring.enabled: root.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true
        ShellButton {
            font.family: ShellTheme.fontFamily
            objectName: "colorPickerCancel"
            text: qsTr("Cancel")
            implicitHeight: Math.max(44, implicitContentHeight + topPadding + bottomPadding)
            DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
        }
        ShellButton {
            font.family: ShellTheme.fontFamily
            objectName: "colorPickerAccept"
            text: qsTr("Use color")
            implicitHeight: Math.max(44, implicitContentHeight + topPadding + bottomPadding)
            enabled: editor.valid
            DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
        }
    }
}
