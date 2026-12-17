pragma ComponentBehavior: Bound

import QtQuick
import QtWebEngine
import HyprShelld.MailRenderer 1.0

WebEngineView {
    id: document

    required property string fragment
    required property string stylesheet
    property url sourceDocument
    property bool ready: false
    property bool failed: false

    objectName: "emailWebDocument"
    profile: MailProfile { id: isolated }
    backgroundColor: "transparent"
    audioMuted: true
    focus: false
    settings.javascriptEnabled: false
    settings.javascriptCanOpenWindows: false
    settings.javascriptCanAccessClipboard: false
    settings.javascriptCanPaste: false
    settings.localStorageEnabled: false
    settings.localContentCanAccessFileUrls: false
    settings.localContentCanAccessRemoteUrls: false
    settings.autoLoadImages: false
    settings.autoLoadIconsForPage: false
    settings.dnsPrefetchEnabled: false
    settings.hyperlinkAuditingEnabled: false
    settings.navigateOnDropEnabled: false
    settings.pluginsEnabled: false
    settings.pdfViewerEnabled: false
    settings.webGLEnabled: false
    settings.screenCaptureEnabled: false
    settings.fullScreenSupportEnabled: false
    settings.errorPageEnabled: false
    settings.focusOnNavigationEnabled: false
    settings.unknownUrlSchemePolicy: WebEngineSettings.DisallowUnknownUrlSchemes

    Component.onCompleted: {
        sourceDocument = isolated.prepare(fragment, stylesheet);
        if (sourceDocument.toString())
            url = sourceDocument;
        else
            failed = true;
    }
    onNavigationRequested: request => {
        if (!request.isMainFrame || request.url.toString() !== sourceDocument.toString())
            request.reject();
    }
    onContextMenuRequested: request => request.accepted = true
    onPermissionRequested: permission => permission.deny()
    onRenderProcessTerminated: failed = true
    onLoadingChanged: info => {
        if (info.status === WebEngineLoadingInfo.LoadSucceededStatus)
            ready = true;
        else if (info.status === WebEngineLoadingInfo.LoadFailedStatus)
            failed = true;
    }
    Timer {
        running: !document.ready && !document.failed
        interval: 8000
        onTriggered: document.failed = true
    }
}
