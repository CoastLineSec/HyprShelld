import QtQuick
import QtQuick.Controls
import QtQuick.Templates as T

ScrollView {
    id: view

    property bool reserveScrollBar: false
    // Width-dependent content needs a fixed gutter to avoid feeding its measured
    // height back into the available width as the scrollbar appears.
    property bool stableGutter: false
    readonly property real gutter: stableGutter ? ScrollBar.vertical.implicitWidth
        : reserveScrollBar ? effectiveScrollBarWidth : 0
    leftPadding: mirrored ? Math.max(horizontalPadding, gutter) : horizontalPadding
    rightPadding: mirrored ? horizontalPadding : Math.max(horizontalPadding, gutter)

    property bool revealFocus: false
    // Let Qt move focus first. A mouse click or a restored draft must not
    // pull the page away from the user's scroll position.
    onActiveFocusChanged: if (revealFocus && activeFocus) Qt.callLater(revealKeyboardFocus)
    Connections {
        target: view.revealFocus && view.activeFocus ? view.Window.window : null
        function onActiveFocusItemChanged() { Qt.callLater(view.revealKeyboardFocus); }
    }

    function revealKeyboardFocus() {
        const viewport = contentItem as Flickable;
        if (!revealFocus || !activeFocus || !viewport || !visible)
            return;
        let control = Window.window?.activeFocusItem;
        // Editable spin boxes give focus to an internal text input.
        while (control && control !== viewport && !control.activeFocusOnTab && !(control instanceof T.Control)
                && !(control instanceof T.TextField) && !(control instanceof T.TextArea))
            control = control.parent;
        if (!control || control === viewport || control === view || !control.visible)
            return;
        const reason = (control as T.Control)?.focusReason ?? (control as T.TextField)?.focusReason
            ?? (control as T.TextArea)?.focusReason ?? Qt.TabFocusReason;
        if (reason !== Qt.TabFocusReason && reason !== Qt.BacktabFocusReason && reason !== Qt.ShortcutFocusReason)
            return;
        let ancestor = control.parent;
        while (ancestor && ancestor !== viewport.contentItem)
            ancestor = ancestor.parent;
        if (!ancestor)
            return;
        const point = control.mapToItem(viewport.contentItem, 0, 0);
        const top = viewport.contentY;
        const bottom = top + viewport.height;
        const margin = Math.min(6, Math.max(0, (viewport.height - control.height) / 2));
        if (point.y < top || control.height > viewport.height)
            viewport.contentY = Math.max(viewport.originY, point.y - margin);
        else if (point.y + control.height > bottom)
            viewport.contentY = Math.min(viewport.originY + viewport.contentHeight - viewport.height,
                point.y + control.height + margin - viewport.height);
    }

    ScrollBar.vertical: ShellScrollBar {
        parent: view
        x: view.mirrored ? 0 : view.width - width
        y: view.topPadding
        height: view.availableHeight
        active: view.ScrollBar.horizontal.active
    }
    ScrollBar.horizontal: ShellScrollBar {
        parent: view
        x: view.leftPadding
        y: view.height - height
        width: view.availableWidth
        active: view.ScrollBar.vertical.active
    }
}
