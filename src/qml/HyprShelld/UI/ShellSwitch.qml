import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.Switch {
    id: control

    property string controlStyle: ShellTheme.controlStyle
    readonly property bool showState: controlStyle === "structured" && !text
    implicitWidth: Math.max(implicitContentWidth, implicitIndicatorWidth
        + (showState ? stateText.implicitWidth + spacing : 0)) + leftPadding + rightPadding
    implicitHeight: Math.max(44, implicitContentHeight + topPadding + bottomPadding)
    palette.windowText: enabled ? ShellTheme.onSurface : ShellTheme.onSurfaceDisabled

    indicator: ShellSwitchIndicator {
        controlStyle: control.controlStyle
        checked: control.checked
        mirrored: control.mirrored
        visualPosition: control.visualPosition
        focused: control.visualFocus
        pressed: control.down
        hovered: control.hovered
        x: control.text || stateText.visible
            ? (control.mirrored !== !!control.text ? control.leftPadding : control.width - width - control.rightPadding)
            : control.leftPadding + (control.availableWidth - width) / 2
        y: control.topPadding + (control.availableHeight - height) / 2
    }

    Text {
        id: stateText
        visible: control.showState && control.availableWidth >= implicitWidth + control.spacing + control.implicitIndicatorWidth
        anchors.verticalCenter: parent.verticalCenter
        x: control.mirrored ? control.width - control.rightPadding - width : control.leftPadding
        text: control.checked ? qsTr("On") : qsTr("Off")
        color: control.enabled ? ShellTheme.onSurfaceMuted : ShellTheme.onSurfaceDisabled
        font: control.font
        Accessible.ignored: true
    }
}
