import QtQuick
import QtQuick.Controls

ScrollView {
    id: view

    property bool reserveScrollBar: false
    leftPadding: reserveScrollBar && mirrored ? Math.max(horizontalPadding, effectiveScrollBarWidth) : horizontalPadding
    rightPadding: reserveScrollBar && !mirrored ? Math.max(horizontalPadding, effectiveScrollBarWidth) : horizontalPadding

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
