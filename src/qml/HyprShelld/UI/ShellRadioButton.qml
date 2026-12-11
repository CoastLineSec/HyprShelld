import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.RadioButton {
    id: button

    palette.windowText: enabled ? ShellTheme.onSurface : ShellTheme.onSurfaceDisabled
    indicator: ChoiceIndicator {
        control: button
        radio: true
    }
}
