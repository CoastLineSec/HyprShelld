pragma ComponentBehavior: Bound

import QtQuick

// Children use coordinates along the chosen edge and inward from it.
// Inverting the plane keeps text and interactive content upright in a panel.
Item {
    id: root

    property string edge: "top"
    property bool inverse: false
    default property alias content: plane.data
    readonly property Item planeItem: plane

    property Item coordinatePlane: Item {
        id: plane
        parent: root
        width: FrameGeometry.vertical(root.edge) ? root.height : root.width
        height: FrameGeometry.vertical(root.edge) ? root.width : root.height
        transform: Matrix4x4 {
            matrix: {
                switch (root.edge) {
                case "bottom":
                    return Qt.matrix4x4(1, 0, 0, 0, 0, -1, 0, root.height, 0, 0, 1, 0, 0, 0, 0, 1);
                case "left":
                    return Qt.matrix4x4(0, 1, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1);
                case "right":
                    return root.inverse
                        ? Qt.matrix4x4(0, 1, 0, 0, -1, 0, 0, root.height, 0, 0, 1, 0, 0, 0, 0, 1)
                        : Qt.matrix4x4(0, -1, 0, root.width, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1);
                default:
                    return Qt.matrix4x4();
                }
            }
        }
    }
}
