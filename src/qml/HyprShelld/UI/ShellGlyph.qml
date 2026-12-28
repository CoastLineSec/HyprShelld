import QtQuick
import QtQuick.Controls.impl

Item {
    property string name: ""
    property int size: 16

    property color color: ShellTheme.onSurface
    width: size
    height: size
    implicitWidth: size
    implicitHeight: size
    IconImage {
        anchors.centerIn: parent
        source: parent.name.length ? "qrc:/hyprshelld/glyphs/" + parent.name + ".svg" : ""
        sourceSize: Qt.size(parent.size, parent.size)
        color: parent.color
        width: parent.size
        height: width
    }
    Accessible.ignored: true
}
