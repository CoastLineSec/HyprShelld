pragma Singleton

import QtQuick

QtObject {
    readonly property bool fluid: ShellTheme.controlStyle === "fluid"
    readonly property bool structured: ShellTheme.controlStyle === "structured"
    readonly property bool precise: ShellTheme.controlStyle === "precise"
    readonly property bool simple: ShellTheme.controlStyle === "simple"

    // Settings and the bar enable these treatments in their own QML engines.
    property bool active: false
    readonly property int systemContrast: Application.styleHints.accessibility?.contrastPreference ?? 0
    property int contrastPreference: systemContrast
    readonly property bool highContrast: (active ? contrastPreference : systemContrast) === Qt.HighContrast
    readonly property int focusWidth: active && highContrast ? 3 : 2
    readonly property color focusColor: !active ? ShellTheme.primary
        : highContrast ? ShellTheme.onSurface : ShellTheme.accentText

    property bool animationsEnabled: true
    readonly property bool motionEnabled: active && animationsEnabled && !precise
        && !prefersReducedMotion(Application.styleHints.accessibility)
    readonly property int feedbackDuration: !motionEnabled ? 0
        : fluid ? 165 : structured ? 80 : 120
    readonly property int popupDuration: !motionEnabled ? 0
        : fluid ? 220 : structured ? 110 : 145
    readonly property int easing: fluid ? Easing.OutBack
        : structured ? Easing.OutQuad : precise ? Easing.Linear : Easing.OutCubic

    // Qt 6.11 has neither the preference nor its enum. Only read the enum
    // on 6.12+ when the accessibility hints expose the new property.
    function prefersReducedMotion(hints): bool {
        if (hints?.motionPreference === undefined)
            return false;
        // qmllint disable missing-property
        return hints.motionPreference === Qt.ReducedMotion;
        // qmllint enable missing-property
    }

    readonly property int panelGap: precise ? 4 : structured ? 6 : fluid ? 10 : 8
    readonly property int menuRadius: fluid ? 18 : structured ? 8 : precise ? 5 : 12
    readonly property int fieldRadius: fluid ? 15 : structured ? 5 : precise ? 4 : 9
    readonly property int borderWidth: highContrast || precise || structured ? 1 : 0
    readonly property int railHeight: fluid ? 7 : precise ? 4 : structured ? 5 : 6

    function radius(height: real): real {
        return fluid ? height / 2 : Math.min(height / 2, fieldRadius);
    }
}
