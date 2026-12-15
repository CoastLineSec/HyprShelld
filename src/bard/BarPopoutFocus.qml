import QtQuick
import QtQuick.Controls

// Ask for keyboard focus only once per opening. Reacquiring it after a
// window switch would take the user's next keystroke away from that window.
Timer {
    required property Item trigger
    required property bool focused
    required property Item panel
    required property bool pointerInsidePanelOrBar
    // Menus in Qt's overlay temporarily take hover away from the layer.
    // Losing window focus still dismisses the panel while a menu is open.
    readonly property bool pointerInside: pointerInsidePanelOrBar || !!panel?.Overlay.overlay?.visible
    property bool acquired: false
    readonly property bool needsFocus: trigger !== null && !acquired
    signal dismissRequested()

    // Allow a brief focus handoff while crossing the gap to a detached panel.
    interval: 160
    onTriggerChanged: {
        stop();
        acquired = trigger !== null && focused;
    }
    onFocusedChanged: {
        if (focused) {
            stop();
            acquired = trigger !== null;
        } else if (acquired) {
            restart();
        }
    }
    // In click-to-focus mode Hyprland can deliver the click to the
    // previously active client while leaving the keyboard on this layer.
    // Only arm on a real exit, never just because a panel opened by touch.
    onPointerInsideChanged: {
        if (pointerInside && focused)
            stop();
        else if (!pointerInside && acquired && !running)
            restart();
    }
    onTriggered: {
        if (trigger && acquired && (!focused || !pointerInside))
            dismissRequested();
    }
}
