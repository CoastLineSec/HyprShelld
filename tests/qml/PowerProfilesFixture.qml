import QtQml

QtObject {
    property bool available: false
    property list<string> profiles: []
    property string activeProfile: ""
    property bool busy: false
    property string errorText: ""
    property string performanceInhibited: ""
    property string performanceDegraded: ""
    property list<string> requests: []
    function selectProfile(id: string): void { requests.push(id); }
}
