import QtQuick

QtObject {
    property bool available: false
    property int percent: 40
    property int stepPercent: 1
    property int deviceRevision: 1
    property bool busy: false
    property string errorText: ""
    property var requests: []
    function setPercent(value: int): void {
        requests = requests.concat(value);
    }
}
