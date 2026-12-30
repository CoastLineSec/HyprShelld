pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

// A style can keep animating its fade after running becomes false. A
// hidden window never renders the final frame, so release the control.
Loader {
    required property bool running

    active: visible && running && !!Window.window?.visible
    sourceComponent: BusyIndicator {
        Accessible.ignored: true
    }
}
