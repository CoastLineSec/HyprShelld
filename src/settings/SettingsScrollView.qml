import QtQuick
import HyprShelld.UI

ShellScrollView {
    revealFocus: true

    // Direct links can land on unavailable controls or entire cards. Reveal
    // the requested target even when it cannot receive keyboard focus.
    function revealTarget(target: Item) {
        const viewport = contentItem as Flickable;
        if (!viewport || !target || !target.visible || !visible)
            return;
        const top = target.mapToItem(viewport.contentItem, 0, 0).y;
        viewport.cancelFlick();
        viewport.contentY = Math.max(viewport.originY, Math.min(
            top - 8, viewport.originY + viewport.contentHeight - viewport.height));
        let focusTarget = target;
        while (focusTarget && !focusTarget.enabled)
            focusTarget = focusTarget.parent;
        if (focusTarget)
            focusTarget.forceActiveFocus(Qt.ShortcutFocusReason);
    }
}
