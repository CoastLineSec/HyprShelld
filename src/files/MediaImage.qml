pragma ComponentBehavior: Bound

import QtQuick

Image {
    id: image
    required property string path
    required property string kind
    required property double revision
    property bool thumbnail: false
    property int offset: 0
    property int limitMiB: 0
    readonly property bool ready: status === Image.Ready && (sourceSize.width > 1 || sourceSize.height > 1)
    readonly property bool loading: settle.running || status === Image.Loading
    readonly property string request: {
        if (!path || !visible || !(kind === "image" || kind === "video" || (kind === "pdf" && !thumbnail)))
            return "";
        const key = encodeURIComponent(path).replace(/_/g, "%5F").replace(/%/g, "_");
        return "image://filesmedia/" + (thumbnail ? "thumb/" : "preview/") + kind + "/" + offset + "/" + revision + "/" + (limitMiB ? limitMiB + "/" : "") + key;
    }
    asynchronous: true
    cache: false
    fillMode: Image.PreserveAspectFit
    smooth: true
    Accessible.ignored: true

    // Don't queue a decoder for every item that passes through a moving view.
    onRequestChanged: {
        source = "";
        if (request)
            settle.restart();
        else
            settle.stop();
    }
    Timer {
        id: settle
        interval: image.thumbnail ? 120 : 50
        onTriggered: image.source = image.request
    }
}
