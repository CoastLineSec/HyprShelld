import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.CheckBox {
    id: box

    palette.windowText: enabled ? ShellTheme.onSurface : ShellTheme.onSurfaceDisabled
    indicator: ChoiceIndicator {
        control: box
        partial: box.checkState === Qt.PartiallyChecked
    }
}
