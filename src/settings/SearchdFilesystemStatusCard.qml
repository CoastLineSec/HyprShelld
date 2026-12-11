pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Frame {
    id: root

    property string lifecycleStatus: "off"
    property string errorCode: "none"
    property var configRevision: 0
    property var generation: 0
    property var indexedFiles: 0
    property var indexedFolders: 0
    property var indexedContentFiles: 0
    property var indexedMetadataFiles: 0
    property var indexSizeBytes: 0
    property var lastSuccessMilliseconds: -1
    property var skippedCounts: []
    property var configuredRoots: []
    property var rootHealthRows: []
    property bool rootHealthConfigurationCurrent: false
    property bool resultsEnabled: false
    property bool configuredEnabled: false
    property int configuredRootCount: 0
    property bool maintenancePending: false
    property string maintenanceAction: ""
    property string maintenanceStatus: "idle"
    property string maintenanceErrorText: ""
    property bool compact: false
    property bool animationsEnabled: true

    readonly property string normalizedStatus: {
        const accepted = [
            "off", "needs-folders", "building", "ready", "updating",
            "changes-delayed", "partial", "failed", "deleting",
            "unavailable"
        ];
        return accepted.includes(lifecycleStatus)
            ? lifecycleStatus : "unavailable";
    }
    readonly property bool lifecycleBusy:
        normalizedStatus === "building"
        || normalizedStatus === "updating"
        || normalizedStatus === "deleting"
    readonly property bool serviceAvailable:
        normalizedStatus !== "unavailable"
    readonly property bool hasStoredIndex:
        unsignedIsPositive(generation)
        || unsignedIsPositive(indexSizeBytes)
        || unsignedIsPositive(indexedFiles)
        || unsignedIsPositive(indexedFolders)
    readonly property bool retryAvailable:
        !maintenancePending && !lifecycleBusy && serviceAvailable
        && normalizedStatus === "failed"
    readonly property bool rescanAvailable:
        !maintenancePending && !lifecycleBusy && serviceAvailable
        && configuredEnabled && configuredRootCount > 0
        && ["ready", "changes-delayed", "partial"].includes(
            normalizedStatus
        )
    readonly property bool rebuildAvailable:
        !maintenancePending && !lifecycleBusy && serviceAvailable
        && configuredEnabled && configuredRootCount > 0
        && ["ready", "changes-delayed", "partial", "failed"].includes(
            normalizedStatus
        )
    readonly property bool deleteAvailable:
        !maintenancePending && normalizedStatus !== "deleting"
        && serviceAvailable && hasStoredIndex
    readonly property bool skippedDiagnosticsTruncated:
        nonzeroSkippedCount > skippedDiagnostics.length
    readonly property int nonzeroSkippedCount:
        countNonzeroSkippedDiagnostics()
    readonly property var skippedDiagnostics:
        buildSkippedDiagnostics(6)
    readonly property var rootHealthDiagnostics:
        buildRootHealthDiagnostics()
    readonly property string statusTitle: titleForStatus(normalizedStatus)
    readonly property string statusDetail: detailForStatus(normalizedStatus)
    readonly property color stateColor: colorForStatus(normalizedStatus)
    readonly property color stateContainerColor:
        containerColorForStatus(normalizedStatus)
    readonly property color stateContainerForeground:
        containerForegroundForStatus(normalizedStatus)
    readonly property color stateOutline:
        outlineForStatus(normalizedStatus)
    readonly property bool maintenanceMessageVisible:
        maintenancePending || maintenanceStatus !== "idle"
        || maintenanceErrorText.length > 0

    signal retryRequested()
    signal rescanRequested()
    signal rebuildRequested()
    signal deleteRequested()

    objectName: "searchdFilesystemLifecycleCard"
    implicitWidth: 0
    padding: root.compact ? 16 : 20

    background: Rectangle {
        radius: 18
        color: ShellTheme.card
        border.width: 1
        border.color: root.stateOutline
    }

    function unsignedIsPositive(value) {
        const number = Number(value);
        return Number.isFinite(number) && number > 0;
    }

    function formatUnsigned(value) {
        const text = String(value);
        return /^(0|[1-9][0-9]*)$/.test(text) ? text : "0";
    }

    function formatCount(value) {
        const text = String(value);
        return /^(0|[1-9][0-9]*)$/.test(text)
            ? text : qsTr("Unavailable");
    }

    function formatBytes(value) {
        const numeric = Number(value);
        if (!Number.isFinite(numeric) || numeric <= 0)
            return qsTr("0 B");
        const units = [qsTr("B"), qsTr("KiB"), qsTr("MiB"), qsTr("GiB")];
        let size = numeric;
        let unit = 0;
        while (size >= 1024 && unit < units.length - 1) {
            size /= 1024;
            ++unit;
        }
        const decimals = unit === 0 || size >= 100 ? 0 : 1;
        return qsTr("%1 %2").arg(
            Qt.locale().toString(size, "f", decimals)
        ).arg(units[unit]);
    }

    function formatLastSuccess(value) {
        const numeric = Number(value);
        if (!Number.isFinite(numeric) || numeric < 0)
            return qsTr("Not yet");
        const date = new Date(numeric);
        if (Number.isNaN(date.getTime()))
            return qsTr("Unavailable");
        return ShellTime.formatDateTime(date, false);
    }

    function rootPathAt(configuredRootIndex) {
        const index = Number(configuredRootIndex);
        if (!Number.isInteger(index) || index < 0
                || !configuredRoots
                || typeof configuredRoots.length !== "number"
                || index >= configuredRoots.length) {
            return "";
        }
        const configuredRoot = configuredRoots[index];
        if (!configuredRoot || typeof configuredRoot !== "object"
                || configuredRoot.path === undefined) {
            return "";
        }
        return String(configuredRoot.path);
    }

    function rootHealthStatusAccepted(status) {
        return [
            "ready", "partial", "invalid-root", "duplicate-root",
            "unsupported-filesystem", "watch-unavailable", "resource-limit"
        ].includes(String(status));
    }

    function rootHealthStatusLabel(status) {
        switch (status) {
        case "ready": return qsTr("Ready");
        case "partial": return qsTr("Partially indexed");
        case "invalid-root": return qsTr("Invalid folder");
        case "duplicate-root": return qsTr("Duplicate folder");
        case "unsupported-filesystem": return qsTr("Unsupported filesystem");
        case "watch-unavailable": return qsTr("Watch unavailable");
        case "resource-limit": return qsTr("Resource limit reached");
        default: return qsTr("Status unavailable");
        }
    }

    function rootHealthContainerColor(status) {
        if (status === "ready")
            return ShellTheme.successContainer;
        if (["invalid-root", "duplicate-root", "unsupported-filesystem"]
                .includes(status)) {
            return ShellTheme.errorContainer;
        }
        return ShellTheme.warningContainer;
    }

    function rootHealthForegroundColor(status) {
        if (status === "ready")
            return ShellTheme.successContainerForeground;
        if (["invalid-root", "duplicate-root", "unsupported-filesystem"]
                .includes(status)) {
            return ShellTheme.errorContainerForeground;
        }
        return ShellTheme.warningContainerForeground;
    }

    function rootHealthOutlineColor(status) {
        if (status === "ready")
            return ShellTheme.successOutline;
        if (["invalid-root", "duplicate-root", "unsupported-filesystem"]
                .includes(status)) {
            return ShellTheme.errorOutline;
        }
        return ShellTheme.warningOutline;
    }

    function buildRootHealthDiagnostics() {
        const diagnostics = [];
        if (!rootHealthConfigurationCurrent || !rootHealthRows
                || typeof rootHealthRows.length !== "number")
            return diagnostics;
        const seenConfiguredIndices = Object.create(null);
        const bounded = Math.min(64, rootHealthRows.length);
        for (let index = 0; index < bounded; ++index) {
            const row = rootHealthRows[index];
            if (!row || typeof row !== "object")
                continue;
            const configuredRootIndex = Number(row.configuredRootIndex);
            const path = rootPathAt(configuredRootIndex);
            const status = row.status === undefined ? "" : String(row.status);
            if (!Number.isInteger(configuredRootIndex)
                    || path.length === 0
                    || seenConfiguredIndices[configuredRootIndex]
                    || !rootHealthStatusAccepted(status)) {
                continue;
            }
            seenConfiguredIndices[configuredRootIndex] = true;
            diagnostics.push({
                configuredRootIndex: configuredRootIndex,
                path: path,
                status: status,
                statusLabel: rootHealthStatusLabel(status),
                indexedFiles: formatCount(row.indexedFiles),
                indexedFolders: formatCount(row.indexedFolders),
                watchedDirectories: formatCount(row.watchedDirectories)
            });
        }
        return diagnostics;
    }

    function titleForStatus(status) {
        switch (status) {
        case "needs-folders": return qsTr("Needs folders");
        case "building": return qsTr("Building the first index");
        case "ready": return qsTr("Index ready");
        case "updating": return qsTr("Updating the index");
        case "changes-delayed": return qsTr("Changes may be delayed");
        case "partial": return qsTr("Index partially available");
        case "failed": return qsTr("Indexing failed");
        case "deleting": return qsTr("Deleting the stored index");
        case "unavailable": return qsTr("Index status unavailable");
        default: return qsTr("File search is off");
        }
    }

    function detailForStatus(status) {
        switch (status) {
        case "needs-folders":
            return qsTr("File search is enabled, but there is no accepted folder to index. Add and save at least one readable folder.");
        case "building":
            return qsTr("Searchd is scanning the saved folders into a new private index. File and folder results remain unavailable until a generation is committed.");
        case "ready":
            return root.resultsEnabled
                ? qsTr("Files and folders are searchable from the committed generation shown below.")
                : qsTr("The stored index is ready, but file and folder results are currently withheld by the saved configuration.");
        case "updating":
            return qsTr("Searchd is building a replacement beside the committed index. Current committed file and folder results remain searchable; newly eligible results appear only after the replacement generation commits.");
        case "changes-delayed":
            return qsTr("The committed index remains searchable, but filesystem watching is delayed or unavailable. A rescan can catch up with changes.");
        case "partial":
            return qsTr("The committed index is searchable, but some entries were skipped and later filesystem changes may be delayed while recursive watching is unavailable. Review the bounded diagnostics below; a rescan catches later changes and retries corrected entries.");
        case "failed":
            return qsTr("Searchd could not build or maintain the index. Any last committed generation is retained until a retry succeeds or you delete it.");
        case "deleting":
            return qsTr("Searchd is closing and removing its private database and companion files. Selected source folders are never deleted.");
        case "unavailable":
            return qsTr("Searchd did not provide a valid lifecycle snapshot. Saved folders and privacy settings remain separate and unchanged.");
        default:
            return root.hasStoredIndex
                ? qsTr("Traversal and file results are stopped. The existing private index is retained until you enable search again or delete it separately.")
                : qsTr("Traversal, watching, and file or folder results are stopped. No committed index is reported.");
        }
    }

    function colorForStatus(status) {
        if (status === "ready")
            return ShellTheme.success;
        if (["failed", "unavailable"].includes(status))
            return ShellTheme.error;
        if (["needs-folders", "changes-delayed", "partial", "deleting"]
                .includes(status)) {
            return ShellTheme.warning;
        }
        if (["building", "updating"].includes(status))
            return ShellTheme.primary;
        return ShellTheme.onSurfaceMuted;
    }

    function containerColorForStatus(status) {
        if (status === "ready")
            return ShellTheme.successContainer;
        if (["failed", "unavailable"].includes(status))
            return ShellTheme.errorContainer;
        if (["needs-folders", "changes-delayed", "partial", "deleting"]
                .includes(status)) {
            return ShellTheme.warningContainer;
        }
        if (["building", "updating"].includes(status))
            return ShellTheme.primaryContainer;
        return ShellTheme.well;
    }

    function containerForegroundForStatus(status) {
        if (status === "ready")
            return ShellTheme.successContainerForeground;
        if (["failed", "unavailable"].includes(status))
            return ShellTheme.errorContainerForeground;
        if (["needs-folders", "changes-delayed", "partial", "deleting"]
                .includes(status)) {
            return ShellTheme.warningContainerForeground;
        }
        if (["building", "updating"].includes(status))
            return ShellTheme.primaryContainerForeground;
        return ShellTheme.onSurfaceMuted;
    }

    function outlineForStatus(status) {
        if (status === "ready")
            return ShellTheme.successOutline;
        if (["failed", "unavailable"].includes(status))
            return ShellTheme.errorOutline;
        if (["needs-folders", "changes-delayed", "partial", "deleting"]
                .includes(status)) {
            return ShellTheme.warningOutline;
        }
        if (["building", "updating"].includes(status))
            return ShellTheme.primary;
        return ShellTheme.outline;
    }

    function skippedLabel(code) {
        switch (code) {
        case "invalid-roots": return qsTr("Invalid folders");
        case "duplicate-roots": return qsTr("Duplicate folders");
        case "unsupported-filesystem-roots":
            return qsTr("Unsupported folder filesystems");
        case "hidden-entries": return qsTr("Hidden entries");
        case "symbolic-links": return qsTr("Symbolic links");
        case "rejected-symlink-targets":
            return qsTr("Link targets outside policy");
        case "mount-boundaries": return qsTr("Nested mount boundaries");
        case "unsupported-filesystem-entries":
            return qsTr("Unsupported filesystem entries");
        case "special-entries": return qsTr("Special filesystem entries");
        case "invalid-names": return qsTr("Invalid names");
        case "invalid-attributes": return qsTr("Invalid attributes");
        case "excluded-entries": return qsTr("Configured exclusions");
        case "over-depth-limit": return qsTr("Depth limit");
        case "over-path-limit": return qsTr("Path-length limit");
        case "access-failures": return qsTr("Access failures");
        case "loops": return qsTr("Directory loops");
        case "duplicate-directory-targets":
            return qsTr("Duplicate directory targets");
        case "entry-limit": return qsTr("Index entry limit");
        case "extraction-unsupported-types":
            return qsTr("Unsupported extraction file types");
        case "extraction-source-disabled":
            return qsTr("Extraction sources disabled by policy");
        case "extraction-size-limit-exceeded":
            return qsTr("Extraction size limit");
        case "extraction-encrypted-documents":
            return qsTr("Encrypted documents");
        case "extraction-changed-files":
            return qsTr("Files changed during extraction");
        case "extraction-resource-limits":
            return qsTr("Extraction resource limits");
        case "extraction-failures": return qsTr("Extraction failures");
        case "extraction-time-budget-exceeded":
            return qsTr("Extraction time limit");
        case "media-unsupported-types":
            return qsTr("Unsupported media file types");
        case "media-size-limit-exceeded":
            return qsTr("Media metadata size limit");
        case "media-time-budget-exceeded":
            return qsTr("Media metadata time limit");
        case "media-resource-limits":
            return qsTr("Media metadata resource limits");
        case "media-failures": return qsTr("Media metadata failures");
        case "xattr-unsupported-filesystems":
            return qsTr("Filesystems without user attributes");
        case "xattr-access-failures":
            return qsTr("Extended-attribute access failures");
        case "xattr-invalid-text-values":
            return qsTr("Invalid textual extended attributes");
        case "xattr-resource-limits":
            return qsTr("Extended-attribute resource limits");
        case "xattr-time-budget-exceeded":
            return qsTr("Extended-attribute time limit");
        case "xattr-failures":
            return qsTr("Extended-attribute failures");
        default: return qsTr("Other skipped entries");
        }
    }

    function countNonzeroSkippedDiagnostics() {
        if (!skippedCounts || typeof skippedCounts.length !== "number")
            return 0;
        let count = 0;
        const bounded = Math.min(37, skippedCounts.length);
        for (let index = 0; index < bounded; ++index) {
            const row = skippedCounts[index];
            if (row && unsignedIsPositive(row.count))
                ++count;
        }
        return count;
    }

    function buildSkippedDiagnostics(limit) {
        const diagnostics = [];
        if (!skippedCounts || typeof skippedCounts.length !== "number")
            return diagnostics;
        const bounded = Math.min(37, skippedCounts.length);
        for (let index = 0; index < bounded; ++index) {
            const row = skippedCounts[index];
            if (!row || !unsignedIsPositive(row.count))
                continue;
            diagnostics.push({
                code: row.code === undefined ? "" : String(row.code),
                label: skippedLabel(row.code),
                count: formatCount(row.count)
            });
            if (diagnostics.length >= limit)
                break;
        }
        return diagnostics;
    }

    function errorDetail(code) {
        switch (code) {
        case "invalid-policy":
            return qsTr("The saved indexing policy was rejected.");
        case "database-location-rejected":
            return qsTr("Searchd rejected the index storage location.");
        case "filesystem-capability-unavailable":
            return qsTr("Required local filesystem safety checks are unavailable.");
        case "resource-limit-reached":
            return qsTr("Indexing reached a bounded resource limit.");
        case "storage-failure":
            return qsTr("The private index could not be stored safely.");
        case "database-failure":
            return qsTr("The private index database failed its operation or integrity check.");
        case "generation-exhausted":
            return qsTr("Searchd cannot allocate another index generation.");
        case "cancelled":
            return qsTr("The indexing operation was cancelled.");
        case "configuration-unavailable":
            return qsTr("The saved Searchd configuration is unavailable.");
        case "no-accepted-roots":
            return qsTr("No selected folder passed the indexing safety checks.");
        case "index-deleted":
            return qsTr("The stored index was deleted. Choose Retry to build a new one from the saved folders.");
        case "invalid-state":
            return qsTr("Searchd returned an invalid lifecycle snapshot.");
        default: return "";
        }
    }

    function maintenanceTitleText() {
        if (maintenancePending) {
            switch (maintenanceAction) {
            case "delete": return qsTr("Requesting index deletion…");
            case "rebuild": return qsTr("Requesting a rebuild…");
            case "retry": return qsTr("Requesting a retry…");
            default: return qsTr("Requesting a rescan…");
            }
        }
        switch (maintenanceStatus) {
        case "accepted":
            if (maintenanceAction === "delete")
                return qsTr("Index deletion accepted");
            if (maintenanceAction === "rebuild")
                return qsTr("Rebuild accepted");
            if (maintenanceAction === "retry")
                return qsTr("Retry accepted");
            return qsTr("Rescan accepted");
        case "unavailable": return qsTr("Maintenance is unavailable");
        case "service-unavailable": return qsTr("Searchd is unavailable");
        case "invalid-response": return qsTr("Searchd returned an invalid response");
        default: return maintenanceErrorText.length > 0
            ? qsTr("Maintenance request failed") : "";
        }
    }

    function maintenanceDetailText() {
        if (maintenanceErrorText.length > 0)
            return maintenanceErrorText;
        if (maintenancePending)
            return qsTr("Waiting for Searchd to accept or reject the request.");
        if (maintenanceStatus === "accepted") {
            return qsTr("The request was accepted. The lifecycle state and metrics above remain the authority for actual progress and completion.");
        }
        if (maintenanceStatus === "service-unavailable")
            return qsTr("Start or recover Searchd before trying this action again.");
        if (maintenanceStatus === "invalid-response")
            return qsTr("No maintenance action was assumed. Refresh Searchd status before retrying.");
        if (maintenanceStatus === "unavailable")
            return qsTr("Searchd did not accept this maintenance action in its current state.");
        return "";
    }

    function requestDeleteConfirmation() {
        if (deleteAvailable)
            deleteDialog.open();
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 16

        GridLayout {
            Layout.fillWidth: true
            columns: root.compact ? 1 : 2
            columnSpacing: 16
            rowSpacing: 12

            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                Item {
                    Layout.preferredWidth: 56
                    Layout.preferredHeight: 56
                    Accessible.ignored: true

                    Rectangle {
                        anchors.fill: parent
                        radius: 18
                        color: root.stateContainerColor
                        border.width: 1
                        border.color: root.stateOutline

                        Rectangle {
                            id: statusPulse

                            objectName: "searchdFilesystemStatusPulse"
                            width: 18
                            height: 18
                            radius: 9
                            anchors.centerIn: parent
                            color: root.stateColor
                        }

                        SequentialAnimation {
                            id: pulseAnimation

                            objectName: "searchdFilesystemPulseAnimation"
                            running: root.lifecycleBusy
                                && root.animationsEnabled
                                && root.visible
                            loops: Animation.Infinite
                            alwaysRunToEnd: false

                            NumberAnimation {
                                target: statusPulse
                                property: "opacity"
                                from: 1
                                to: 0.38
                                duration: 620
                                easing.type: Easing.InOutSine
                            }
                            NumberAnimation {
                                target: statusPulse
                                property: "opacity"
                                from: 0.38
                                to: 1
                                duration: 620
                                easing.type: Easing.InOutSine
                            }
                        }
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    spacing: 3

                    Label {
                        objectName: "searchdFilesystemStatusTitle"
                        Layout.fillWidth: true
                        text: root.statusTitle
                        color: ShellTheme.onSurface
                        font.pixelSize: 20
                        font.weight: Font.DemiBold
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                        Accessible.role: Accessible.Heading
                        Accessible.name: text
                    }

                    Label {
                        objectName: "searchdFilesystemStatusDetail"
                        Layout.fillWidth: true
                        text: root.statusDetail
                        color: ShellTheme.onSurfaceMuted
                        font.pixelSize: 12
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                        Accessible.name: text
                    }
                }
            }

            Frame {
                Layout.fillWidth: root.compact
                Layout.alignment: root.compact
                    ? Qt.AlignLeft : Qt.AlignRight | Qt.AlignVCenter
                padding: 10

                background: Rectangle {
                    radius: 11
                    color: root.stateContainerColor
                    border.width: 1
                    border.color: root.stateOutline
                }

                Label {
                    objectName: "searchdFilesystemStatusBadge"
                    anchors.fill: parent
                    text: root.resultsEnabled
                        ? qsTr("Results enabled")
                        : qsTr("Results withheld")
                    color: root.stateContainerForeground
                    font.pixelSize: 11
                    font.weight: Font.DemiBold
                    textFormat: Text.PlainText
                    Accessible.name: text
                }
            }
        }

        GridLayout {
            Layout.fillWidth: true
            columns: root.compact ? 2 : 3
            columnSpacing: 8
            rowSpacing: 8

            Repeater {
                model: [
                    {
                        id: "files",
                        label: qsTr("Indexed files"),
                        value: root.formatCount(root.indexedFiles)
                    },
                    {
                        id: "folders",
                        label: qsTr("Indexed folders"),
                        value: root.formatCount(root.indexedFolders)
                    },
                    {
                        id: "content-files",
                        label: qsTr("Files with content"),
                        value: root.formatCount(root.indexedContentFiles)
                    },
                    {
                        id: "metadata-files",
                        label: qsTr("Files with metadata"),
                        value: root.formatCount(root.indexedMetadataFiles)
                    },
                    {
                        id: "size",
                        label: qsTr("Stored index"),
                        value: root.formatBytes(root.indexSizeBytes)
                    },
                    {
                        id: "updated",
                        label: qsTr("Last success"),
                        value: root.formatLastSuccess(
                            root.lastSuccessMilliseconds
                        )
                    }
                ]

                delegate: Frame {
                    id: metric

                    required property var modelData
                    objectName: "searchdFilesystemMetric-" + modelData.id
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    padding: 11

                    background: Rectangle {
                        radius: 12
                        color: ShellTheme.well
                        border.width: 1
                        border.color: ShellTheme.outline
                    }

                    ColumnLayout {
                        anchors.fill: parent
                        spacing: 2

                        Label {
                            Layout.fillWidth: true
                            text: metric.modelData.label
                            color: ShellTheme.onSurfaceMuted
                            font.pixelSize: 10
                            elide: Text.ElideRight
                            textFormat: Text.PlainText
                        }

                        Label {
                            objectName: "searchdFilesystemMetricValue-"
                                + metric.modelData.id
                            Layout.fillWidth: true
                            text: metric.modelData.value
                            color: ShellTheme.onSurface
                            font.pixelSize: 15
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                            textFormat: Text.PlainText
                            Accessible.name: qsTr("%1: %2").arg(
                                metric.modelData.label
                            ).arg(text)
                        }
                    }
                }
            }
        }

        GridLayout {
            Layout.fillWidth: true
            columns: root.compact ? 1 : 2
            columnSpacing: 16
            rowSpacing: 4

            Label {
                objectName: "searchdFilesystemGeneration"
                Layout.fillWidth: true
                text: qsTr("Index generation  %1").arg(
                    root.formatUnsigned(root.generation)
                )
                color: ShellTheme.onSurfaceMuted
                font.pixelSize: 11
                textFormat: Text.PlainText
                Accessible.name: text
            }

            Label {
                objectName: "searchdFilesystemConfigRevision"
                Layout.fillWidth: true
                text: qsTr("Configuration revision  %1").arg(
                    root.formatUnsigned(root.configRevision)
                )
                color: ShellTheme.onSurfaceMuted
                font.pixelSize: 11
                horizontalAlignment: root.compact
                    ? Text.AlignLeft : Text.AlignRight
                textFormat: Text.PlainText
                Accessible.name: text
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: ShellTheme.outline
        }


        ColumnLayout {
            objectName: "searchdFilesystemRootHealthSection"
            Layout.fillWidth: true
            visible: root.configuredRootCount > 0
            spacing: 8

            RowLayout {
                Layout.fillWidth: true

                Label {
                    Layout.fillWidth: true
                    text: qsTr("Selected folder health")
                    color: ShellTheme.onSurface
                    font.weight: Font.DemiBold
                    textFormat: Text.PlainText
                    Accessible.role: Accessible.Heading
                    Accessible.name: text
                }

                Label {
                    visible: root.rootHealthDiagnostics.length > 0
                    text: qsTr("%1 of %2 reported").arg(
                        root.rootHealthDiagnostics.length
                    ).arg(root.configuredRootCount)
                    color: ShellTheme.onSurfaceMuted
                    font.pixelSize: 11
                    textFormat: Text.PlainText
                }
            }

            Label {
                objectName: "searchdFilesystemNoRootHealth"
                Layout.fillWidth: true
                visible: root.rootHealthDiagnostics.length === 0
                text: root.rootHealthConfigurationCurrent
                    ? qsTr("Per-folder health is not reported for this lifecycle snapshot.")
                    : qsTr("Awaiting updated folder health for the saved settings. Index totals and maintenance remain available above and below.")
                color: ShellTheme.onSurfaceMuted
                font.pixelSize: 11
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                Accessible.name: text
            }

            Repeater {
                model: root.rootHealthDiagnostics

                delegate: Frame {
                    id: rootHealthRow

                    required property var modelData
                    objectName: "searchdFilesystemRootHealth-"
                        + modelData.configuredRootIndex
                    Layout.fillWidth: true
                    padding: 11

                    background: Rectangle {
                        radius: 12
                        color: root.rootHealthContainerColor(
                            rootHealthRow.modelData.status
                        )
                        border.width: 1
                        border.color: root.rootHealthOutlineColor(
                            rootHealthRow.modelData.status
                        )
                    }

                    GridLayout {
                        anchors.fill: parent
                        columns: root.compact ? 1 : 2
                        columnSpacing: 12
                        rowSpacing: 5

                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            spacing: 2

                            Label {
                                objectName: "searchdFilesystemRootHealthPath-"
                                    + rootHealthRow.modelData
                                        .configuredRootIndex
                                Layout.fillWidth: true
                                text: qsTr("Folder %1 · %2").arg(
                                    rootHealthRow.modelData
                                        .configuredRootIndex + 1
                                ).arg(rootHealthRow.modelData.path)
                                color: root.rootHealthForegroundColor(
                                    rootHealthRow.modelData.status
                                )
                                font.weight: Font.DemiBold
                                elide: Text.ElideMiddle
                                textFormat: Text.PlainText
                                Accessible.name: text
                            }

                            Label {
                                objectName: "searchdFilesystemRootHealthStatus-"
                                    + rootHealthRow.modelData
                                        .configuredRootIndex
                                Layout.fillWidth: true
                                text: rootHealthRow.modelData.statusLabel
                                color: root.rootHealthForegroundColor(
                                    rootHealthRow.modelData.status
                                )
                                font.pixelSize: 11
                                textFormat: Text.PlainText
                                Accessible.name: text
                            }
                        }

                        Label {
                            Layout.fillWidth: root.compact
                            Layout.alignment: root.compact
                                ? Qt.AlignLeft : Qt.AlignRight
                            text: qsTr("%1 files · %2 folders · %3 watched")
                                .arg(rootHealthRow.modelData.indexedFiles)
                                .arg(rootHealthRow.modelData.indexedFolders)
                                .arg(rootHealthRow.modelData
                                    .watchedDirectories)
                            color: root.rootHealthForegroundColor(
                                rootHealthRow.modelData.status
                            )
                            font.pixelSize: 11
                            textFormat: Text.PlainText
                            Accessible.name: text
                        }
                    }
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            visible: root.configuredRootCount > 0
            color: ShellTheme.outline
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 8

            RowLayout {
                Layout.fillWidth: true

                Label {
                    Layout.fillWidth: true
                    text: qsTr("Skipped while indexing")
                    color: ShellTheme.onSurface
                    font.weight: Font.DemiBold
                    textFormat: Text.PlainText
                }

                Label {
                    visible: root.nonzeroSkippedCount > 0
                    text: qsTr("%1 categories").arg(
                        root.nonzeroSkippedCount
                    )
                    color: ShellTheme.warning
                    font.pixelSize: 11
                    textFormat: Text.PlainText
                }
            }

            Label {
                objectName: "searchdFilesystemNoSkippedDiagnostics"
                Layout.fillWidth: true
                visible: root.skippedDiagnostics.length === 0
                text: qsTr("No skipped entries are reported for this lifecycle snapshot.")
                color: ShellTheme.onSurfaceMuted
                font.pixelSize: 11
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                Accessible.name: text
            }

            Repeater {
                model: root.skippedDiagnostics

                delegate: RowLayout {
                    id: skippedRow

                    required property var modelData
                    objectName: "searchdFilesystemSkipped-"
                        + modelData.code
                    Layout.fillWidth: true
                    spacing: 8

                    Rectangle {
                        Layout.preferredWidth: 6
                        Layout.preferredHeight: 6
                        radius: 3
                        color: ShellTheme.warning
                        Accessible.ignored: true
                    }

                    Label {
                        Layout.fillWidth: true
                        text: skippedRow.modelData.label
                        color: ShellTheme.onSurfaceMuted
                        font.pixelSize: 11
                        elide: Text.ElideRight
                        textFormat: Text.PlainText
                    }

                    Label {
                        text: skippedRow.modelData.count
                        color: ShellTheme.onSurface
                        font.pixelSize: 11
                        font.weight: Font.DemiBold
                        textFormat: Text.PlainText
                        Accessible.name: qsTr("%1 skipped: %2").arg(
                            skippedRow.modelData.label
                        ).arg(text)
                    }
                }
            }

            Label {
                objectName: "searchdFilesystemSkippedTruncated"
                Layout.fillWidth: true
                visible: root.skippedDiagnosticsTruncated
                text: qsTr("%1 more skipped categories are available in the bounded runtime report.").arg(
                    root.nonzeroSkippedCount - root.skippedDiagnostics.length
                )
                color: ShellTheme.onSurfaceMuted
                font.pixelSize: 11
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                Accessible.name: text
            }

            Label {
                objectName: "searchdFilesystemLifecycleError"
                Layout.fillWidth: true
                visible: root.errorCode.length > 0
                    && root.errorCode !== "none"
                text: {
                    const detail = root.errorDetail(root.errorCode);
                    return detail.length > 0
                        ? qsTr("%1 Error code: %2.").arg(detail).arg(
                            root.errorCode
                        )
                        : qsTr("Searchd reported error code: %1.").arg(
                            root.errorCode
                        );
                }
                color: ShellTheme.error
                font.pixelSize: 11
                wrapMode: Text.Wrap
                maximumLineCount: 4
                elide: Text.ElideRight
                textFormat: Text.PlainText
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
        }

        Frame {
            objectName: "searchdFilesystemMaintenanceMessage"
            Layout.fillWidth: true
            visible: root.maintenanceMessageVisible
            padding: 12

            background: Rectangle {
                radius: 12
                color: root.maintenanceStatus === "accepted"
                    ? ShellTheme.infoContainer : ShellTheme.errorContainer
                border.width: 1
                border.color: root.maintenanceStatus === "accepted"
                    ? ShellTheme.infoOutline : ShellTheme.errorOutline
            }

            ColumnLayout {
                anchors.fill: parent
                spacing: 3

                Label {
                    objectName: "searchdFilesystemMaintenanceTitle"
                    Layout.fillWidth: true
                    text: root.maintenanceTitleText()
                    color: root.maintenanceStatus === "accepted"
                        ? ShellTheme.infoContainerForeground
                        : ShellTheme.errorContainerForeground
                    font.weight: Font.DemiBold
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    Accessible.role: Accessible.AlertMessage
                    Accessible.name: text
                }

                Label {
                    objectName: "searchdFilesystemMaintenanceDetail"
                    Layout.fillWidth: true
                    text: root.maintenanceDetailText()
                    color: root.maintenanceStatus === "accepted"
                        ? ShellTheme.infoContainerForeground
                        : ShellTheme.errorContainerForeground
                    font.pixelSize: 11
                    wrapMode: Text.Wrap
                    maximumLineCount: 4
                    elide: Text.ElideRight
                    textFormat: Text.PlainText
                    Accessible.name: text
                }
            }
        }

        GridLayout {
            Layout.fillWidth: true
            columns: root.compact ? 1 : 4
            columnSpacing: 10
            rowSpacing: 10

            ShellButton {
                objectName: "retrySearchdFilesystemIndexButton"
                Layout.fillWidth: root.compact
                visible: root.normalizedStatus === "failed"
                text: root.maintenancePending
                        && root.maintenanceAction === "rescan"
                    ? qsTr("Retrying…") : qsTr("Retry")
                implicitHeight: Math.max(
                    44,
                    implicitBackgroundHeight,
                    implicitContentHeight + topPadding + bottomPadding
                )
                enabled: root.retryAvailable
                Accessible.name: qsTr("Retry the Searchd filesystem index")
                Accessible.description: qsTr("Ask Searchd to build or update the saved file and folder index again")
                onClicked: root.retryRequested()
            }

            ShellButton {
                objectName: "rescanSearchdFilesystemIndexButton"
                Layout.fillWidth: root.compact
                visible: root.normalizedStatus !== "failed"
                text: root.maintenancePending
                        && root.maintenanceAction === "rescan"
                    ? qsTr("Rescanning…") : qsTr("Rescan now")
                implicitHeight: Math.max(
                    44,
                    implicitBackgroundHeight,
                    implicitContentHeight + topPadding + bottomPadding
                )
                enabled: root.rescanAvailable
                Accessible.name: qsTr("Rescan selected folders now")
                Accessible.description: qsTr("Build a replacement index from the currently saved folder and traversal policy")
                onClicked: root.rescanRequested()
            }

            ShellButton {
                objectName: "rebuildSearchdFilesystemIndexButton"
                Layout.fillWidth: root.compact
                text: root.maintenancePending
                        && root.maintenanceAction === "rebuild"
                    ? qsTr("Rebuilding…") : qsTr("Rebuild index")
                implicitHeight: Math.max(
                    44,
                    implicitBackgroundHeight,
                    implicitContentHeight + topPadding + bottomPadding
                )
                enabled: root.rebuildAvailable
                Accessible.name: qsTr("Rebuild the Searchd filesystem index")
                Accessible.description: qsTr("Explicitly rebuild every supported field from the complete saved policy in a fresh replacement generation")
                onClicked: root.rebuildRequested()
            }

            Item {
                visible: !root.compact
                Layout.fillWidth: true
            }

            ShellButton {
                id: deleteButton

                objectName: "deleteSearchdFilesystemIndexButton"
                Layout.fillWidth: root.compact
                text: root.normalizedStatus === "deleting"
                    ? qsTr("Deleting…") : qsTr("Delete stored index")
                implicitHeight: Math.max(
                    44,
                    implicitBackgroundHeight,
                    implicitContentHeight + topPadding + bottomPadding
                )
                enabled: root.deleteAvailable
                Accessible.name: qsTr("Delete the stored Searchd index")
                Accessible.description: qsTr("Open a confirmation before removing Searchd's private database and companion files")
                onClicked: root.requestDeleteConfirmation()

                contentItem: Label {
                    text: deleteButton.text
                    color: deleteButton.enabled
                        ? ShellTheme.error : ShellTheme.onSurfaceDisabled
                    font.weight: Font.DemiBold
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }
        }
    }

    ShellDialog {
        id: deleteDialog

        property bool requestSubmitted: false

        objectName: "searchdFilesystemDeleteDialog"
        title: qsTr("Delete stored Searchd index?")
        modal: true
        width: Math.min(560, Math.max(280, root.width - 32))
        closePolicy: Popup.CloseOnEscape
        standardButtons: Dialog.NoButton
        palette.window: ShellTheme.card
        palette.windowText: ShellTheme.onSurface
        palette.base: ShellTheme.card
        palette.text: ShellTheme.onSurface
        palette.button: ShellTheme.floating
        palette.buttonText: ShellTheme.onSurface
        palette.highlight: ShellTheme.primary
        palette.highlightedText: ShellTheme.primaryForeground
        palette.disabled.window: ShellTheme.card
        palette.disabled.windowText: ShellTheme.onSurfaceDisabled
        palette.disabled.base: ShellTheme.card
        palette.disabled.text: ShellTheme.onSurfaceDisabled
        palette.disabled.button: ShellTheme.floating
        palette.disabled.buttonText: ShellTheme.onSurfaceDisabled

        background: Rectangle {
            objectName: "searchdFilesystemDeleteDialogBackground"
            radius: 18
            color: ShellTheme.card
            border.width: 1
            border.color: ShellTheme.outlineStrong
        }

        onOpened: {
            requestSubmitted = false;
            Qt.callLater(function() {
                if (deleteDialog.opened)
                    cancelDeleteButton.forceActiveFocus();
            });
        }
        onClosed: requestSubmitted = false

        Connections {
            target: root

            function onDeleteAvailableChanged() {
                if (deleteDialog.opened && !root.deleteAvailable)
                    deleteDialog.close();
            }
        }

        contentItem: ColumnLayout {
            spacing: 14

            Frame {
                Layout.fillWidth: true
                padding: 14

                background: Rectangle {
                    radius: 12
                    color: ShellTheme.errorContainer
                    border.width: 1
                    border.color: ShellTheme.errorOutline
                }

                Label {
                    objectName: "searchdFilesystemDeleteWarning"
                    anchors.fill: parent
                    text: qsTr("This removes Searchd's private SQLite database and its WAL and SHM companion files. It does not delete any source file or folder you selected.")
                    color: ShellTheme.errorContainerForeground
                    font.weight: Font.DemiBold
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    Accessible.role: Accessible.AlertMessage
                    Accessible.name: text
                }
            }

            Label {
                objectName: "searchdFilesystemDeleteForensicCopy"
                Layout.fillWidth: true
                text: qsTr("Deletion is not forensic erasure. Copies may remain in filesystem snapshots, storage-device history, backups, or other places outside Searchd's index files.")
                color: ShellTheme.onSurfaceMuted
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                Accessible.name: text
            }

            Label {
                objectName: "searchdFilesystemDeleteRestartNotice"
                Layout.fillWidth: true
                text: qsTr("Your selected-folder and privacy settings remain saved. Searchd builds a fresh index only after Retry, Rescan now, Rebuild index, or a later saved indexing-configuration change.")
                color: ShellTheme.onSurfaceMuted
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                Accessible.name: text
            }
        }

        footer: DialogButtonBox {
            ShellButton {
                id: cancelDeleteButton

                objectName: "cancelSearchdFilesystemIndexDeletionButton"
                text: qsTr("Cancel")
                implicitHeight: Math.max(
                    44,
                    implicitBackgroundHeight,
                    implicitContentHeight + topPadding + bottomPadding
                )
                enabled: !deleteDialog.requestSubmitted
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
                Accessible.name: qsTr("Cancel without deleting the Searchd index")
                onClicked: deleteDialog.reject()
            }

            ShellButton {
                objectName: "confirmSearchdFilesystemIndexDeletionButton"
                text: qsTr("Delete stored index")
                implicitHeight: Math.max(
                    44,
                    implicitBackgroundHeight,
                    implicitContentHeight + topPadding + bottomPadding
                )
                enabled: deleteDialog.opened && root.deleteAvailable
                    && !deleteDialog.requestSubmitted
                highlighted: true
                DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
                Accessible.name: qsTr("Confirm deletion of the stored Searchd index")
                onClicked: {
                    if (!deleteDialog.opened || !root.deleteAvailable
                            || deleteDialog.requestSubmitted) {
                        return;
                    }
                    deleteDialog.requestSubmitted = true;
                    root.deleteRequested();
                    deleteDialog.close();
                }
            }
        }
    }
}
