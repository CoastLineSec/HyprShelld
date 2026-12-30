import QtQuick

// Only delay the presentation. Activation and catalog caching still use
// the controller's immediate pending state.
Timer {
    required property bool active
    required property bool pending
    required property bool empty
    required property string filterText
    property string categoryId: ""

    property bool showProgress: false
    property bool retainNoMatch: false
    readonly property bool showEmpty: active && empty && (!pending || retainNoMatch)

    interval: 150

    function rememberResult() {
        if (!pending)
            retainNoMatch = active && empty && filterText.trim().length > 0;
    }

    function restartDelay() {
        showProgress = false;
        if (!active || !filterText.trim().length)
            retainNoMatch = false;
        if (active && pending) {
            restart();
        } else {
            stop();
            // The field and pending state can change in either order in
            // the same turn. Only remember a settled empty result.
            Qt.callLater(rememberResult);
        }
    }

    onTriggered: {
        retainNoMatch = false;
        showProgress = true;
    }
    onActiveChanged: restartDelay()
    onPendingChanged: restartDelay()
    onFilterTextChanged: restartDelay()
    onCategoryIdChanged: {
        retainNoMatch = false;
        restartDelay();
    }
    onEmptyChanged: {
        if (!empty)
            retainNoMatch = false;
        else
            Qt.callLater(rememberResult);
    }
}
