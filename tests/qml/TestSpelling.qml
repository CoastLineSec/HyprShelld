import QtQuick

QtObject {
    id: provider

    property var languages: ["en_US", "de_DE"]
    property string language: "en_US"
    readonly property bool ready: true
    readonly property string error: ""
    property int serial: 0
    property bool inspected: false
    property string checkedBody: ""
    property string checkedSubject: ""
    property bool delaySuggestions: false
    property int suggestionRequest: 0
    property string addedWord: ""

    signal checked(int request, var subjectIssues, var bodyIssues, bool partial, bool failed)
    signal suggested(int request, var suggestions)
    signal added(int request, bool ok)

    function choose(tag) { language = tag; }

    function issues(text) {
        const result = [];
        for (const word of ["workshp", "sampels"]) {
            const start = text.indexOf(word);
            if (start >= 0 && addedWord !== word)
                result.push({start, length: word.length, word});
        }
        return result.sort((a, b) => a.start - b.start);
    }

    // A visual fixture can close the window before a pending reply runs.
    function post(reply) {
        const owner = provider;
        Qt.callLater(() => {
            if (owner?.ready)
                reply();
        });
    }

    function check(subject, body) {
        const request = ++serial;
        post(() => {
            checked(request, issues(subject), issues(body), false, false);
            checkedSubject = subject;
            checkedBody = body;
            inspected = true;
        });
        return request;
    }

    function suggest(word) {
        const request = ++serial;
        suggestionRequest = request;
        if (!delaySuggestions)
            post(() => suggested(request, word === "workshp" ? ["workshop", "workshops"] : ["samples", "sample"]));
        return request;
    }

    function add(word) {
        const request = ++serial;
        addedWord = word;
        post(() => added(request, true));
        return request;
    }
}
