pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.Dialog {
    footer: Basic.DialogButtonBox {
        id: buttons
        visible: count > 0
        spacing: 6
        delegate: ShellButton {
            width: buttons.count === 1 ? buttons.availableWidth / 2 : undefined
        }
    }
}
