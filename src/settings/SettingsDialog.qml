import QtQuick
import QtQuick.Controls.Basic as Basic
import HyprShelld.UI

ShellDialog {
    id: dialog

    // Focus and confirmation guards depend on opened changing synchronously.
    // Only animate the presentation, and never delay a dismissal.
    property real reveal: 1
    readonly property NumberAnimation entrance: NumberAnimation {
        target: dialog
        property: "reveal"
        from: 0
        to: 1
        duration: SettingsMetrics.popupDuration
        easing.type: SettingsMetrics.easing
    }
    opacity: visible ? Math.min(1, reveal) : 1
    scale: !visible ? 1 : ControlMetrics.fluid ? 0.96 + 0.04 * reveal
        : ControlMetrics.structured ? 0.985 + 0.015 * reveal : 1
    onAboutToShow: {
        if (SettingsMetrics.popupDuration > 0)
            entrance.restart();
    }
    onAboutToHide: finishEntrance()
    function finishEntrance() {
        entrance.stop();
        reveal = 1;
    }
    Connections {
        target: SettingsMetrics
        function onPopupDurationChanged() { dialog.finishEntrance(); }
    }

    padding: ControlMetrics.precise ? 10 : ControlMetrics.fluid ? 16 : 12
    palette.window: ShellTheme.card
    palette.windowText: ShellTheme.onSurface
    palette.disabled.windowText: ShellTheme.onSurfaceDisabled
    background: SettingsSectionBackground {
        objectName: dialog.objectName + "Background"
        radius: SettingsMetrics.sectionRadius + (ControlMetrics.fluid ? 4 : ControlMetrics.simple ? 3 : 0)
        border.width: 1
        emphasis: ControlMetrics.precise && !SettingsMetrics.highContrast ? ShellTheme.outlineStrong : "transparent"

        Rectangle {
            visible: ControlMetrics.precise && dialog.implicitHeaderHeight > 0
            x: 1
            y: dialog.implicitHeaderHeight - 1
            width: Math.max(0, parent.width - 2)
            height: 1
            color: ShellTheme.outline
        }
        Rectangle {
            visible: (ControlMetrics.structured || ControlMetrics.precise) && dialog.implicitFooterHeight > 0
            x: 1
            y: parent.height - dialog.implicitFooterHeight
            width: Math.max(0, parent.width - 2)
            height: 1
            color: ControlMetrics.precise ? ShellTheme.outline : Qt.alpha(ShellTheme.onSurface, 0.13)
        }
    }

    component Heading: Basic.Label {
        required property int inset

        visible: text.length > 0
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        color: ShellTheme.onSurface
        horizontalAlignment: ControlMetrics.fluid ? Text.AlignHCenter : Text.AlignLeft
        font.pixelSize: SettingsMetrics.headingSize + (ControlMetrics.fluid || ControlMetrics.structured ? 2 : 0)
        font.weight: ControlMetrics.structured ? Font.Bold : Font.DemiBold
        leftPadding: inset + (ControlMetrics.structured ? 9 : 0)
        rightPadding: leftPadding
        topPadding: inset
        bottomPadding: ControlMetrics.precise ? 8 : 4
        Accessible.role: Accessible.Heading
        Accessible.name: text

        Rectangle {
            visible: ControlMetrics.structured
            anchors.left: parent.left
            anchors.leftMargin: parent.inset
            y: parent.topPadding
            width: 3
            height: parent.contentHeight
            radius: 1.5
            color: ShellTheme.primary
        }
    }

    component Actions: Basic.DialogButtonBox {
        spacing: ControlMetrics.precise ? 4 : ControlMetrics.fluid ? 10 : 6
        padding: ControlMetrics.precise ? 10 : ControlMetrics.fluid ? 16 : 12
        delegate: ShellButton {
            width: Basic.DialogButtonBox.buttonBox?.count === 1
                ? Basic.DialogButtonBox.buttonBox.availableWidth / 2 : undefined
        }
        background: null
    }

    header: Heading { text: dialog.title; inset: dialog.padding }
    footer: Actions { visible: count > 0 }
}
