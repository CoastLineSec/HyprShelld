pragma Singleton

import QtQuick

QtObject {
    readonly property bool fluid: ShellTheme.controlStyle === "fluid"
    readonly property bool structured: ShellTheme.controlStyle === "structured"
    readonly property bool precise: ShellTheme.controlStyle === "precise"
    readonly property bool simple: ShellTheme.controlStyle === "simple"
    readonly property bool highContrast: Application.styleHints.accessibility !== undefined
        && Application.styleHints.accessibility.contrastPreference === Qt.HighContrast
    readonly property int menuRadius: fluid ? 18 : structured ? 8 : precise ? 5 : 12
    readonly property int fieldRadius: fluid ? 15 : structured ? 5 : precise ? 4 : 9
    readonly property int borderWidth: highContrast || precise || structured ? 1 : 0
    readonly property int railHeight: fluid ? 7 : precise ? 4 : structured ? 5 : 6

    function radius(height: real): real {
        return fluid ? height / 2 : Math.min(height / 2, fieldRadius);
    }
}
