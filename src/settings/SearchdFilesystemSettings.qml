pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import HyprShelld.UI

ColumnLayout {
    id: root

    property bool authorityEnabled: false
    property var authorityRoots: []
    property string authorityRevisionToken: "0"
    property bool authorityIncludeHidden: false
    property bool authorityFollowSymlinks: false
    property bool authorityIncludeNestedMounts: false
    property bool authorityAllowRemoteFilesystems: false
    property bool authoritySearchTextAndMarkupContents: false
    property bool authoritySearchSourceCodeContents: false
    property bool authoritySearchDocumentContents: false
    property bool authoritySearchDocumentProperties: false
    property bool authoritySearchMediaMetadata: false
    property bool authoritySearchEmbeddedGpsLocation: false
    property bool authoritySearchUserExtendedAttributes: false
    property int authorityMaximumExtractedInputSizeMiB: 5
    property bool authorityShowMatchedExcerpts: false
    property bool configAvailable: false
    property bool operationBusy: false
    property string operationErrorText: ""
    property string indexingOperationErrorText: ""
    property string lifecycleStatus: "off"
    property string lifecycleErrorCode: "none"
    property var lifecycleConfigRevision: 0
    property var lifecycleGeneration: 0
    property var lifecycleIndexedFiles: 0
    property var lifecycleIndexedFolders: 0
    property var lifecycleIndexedContentFiles: 0
    property var lifecycleIndexedMetadataFiles: 0
    property var lifecycleIndexSizeBytes: 0
    property var lifecycleLastSuccessMilliseconds: -1
    property var lifecycleSkippedCounts: []
    property var lifecycleRootHealth: []
    property bool lifecycleResultsEnabled: false
    property bool maintenancePending: false
    property string maintenanceAction: ""
    property string maintenanceStatus: "idle"
    property string maintenanceErrorText: ""
    property bool compact: false
    property bool animationsEnabled: true

    property bool projectionInitialized: false
    property bool trustedEnabled: false
    property var trustedRoots: []
    property bool trustedIncludeHidden: false
    property bool trustedFollowSymlinks: false
    property bool trustedIncludeNestedMounts: false
    property bool trustedAllowRemoteFilesystems: false
    property bool advancedProjectionInitialized: false
    property bool trustedSearchTextAndMarkupContents: false
    property bool trustedSearchSourceCodeContents: false
    property bool trustedSearchDocumentContents: false
    property bool trustedSearchDocumentProperties: false
    property bool trustedSearchMediaMetadata: false
    property bool trustedSearchEmbeddedGpsLocation: false
    property bool trustedSearchUserExtendedAttributes: false
    property int trustedMaximumExtractedInputSizeMiB: 5
    property bool trustedShowMatchedExcerpts: false
    property bool draftEnabled: false
    property var draftRoots: []
    property bool draftIncludeHidden: false
    property bool draftFollowSymlinks: false
    property bool draftIncludeNestedMounts: false
    property bool draftAllowRemoteFilesystems: false
    property bool draftSearchTextAndMarkupContents: false
    property bool draftSearchSourceCodeContents: false
    property bool draftSearchDocumentContents: false
    property bool draftSearchDocumentProperties: false
    property bool draftSearchMediaMetadata: false
    property bool draftSearchEmbeddedGpsLocation: false
    property bool draftSearchUserExtendedAttributes: false
    property int draftMaximumExtractedInputSizeMiB: 5
    property bool draftShowMatchedExcerpts: false
    property var pendingExternalState: null
    property bool externalChangeWhileEditing: false
    property var pendingExternalAdvancedState: null
    property bool advancedExternalChangeWhileEditing: false
    property string localOperationError: ""
    property string advancedLocalOperationError: ""
    property string pendingOperation: ""
    property bool pendingOperationObservedBusy: false
    property string pendingAdvancedOperation: ""
    property bool pendingAdvancedOperationObservedBusy: false

    readonly property var extractedInputSizeChoices: [
        {value: 1, label: qsTr("1 MiB per file")},
        {value: 5, label: qsTr("5 MiB per file")},
        {value: 10, label: qsTr("10 MiB per file")},
        {value: 25, label: qsTr("25 MiB per file")}
    ]

    readonly property bool controlsEnabled:
        configAvailable && !operationBusy && !externalChangeWhileEditing
        && pendingOperation.length === 0
        && pendingAdvancedOperation.length === 0
    readonly property bool advancedControlsEnabled:
        configAvailable && !operationBusy
        && !advancedExternalChangeWhileEditing
        && pendingOperation.length === 0
        && pendingAdvancedOperation.length === 0
    readonly property bool rootsValid:
        draftRoots.length <= 64 && validateRoots(draftRoots).length === 0
    readonly property bool draftValid:
        rootsValid && (!draftEnabled || draftRoots.length > 0)
    readonly property bool hasDraftExtractedSource:
        draftSearchTextAndMarkupContents
        || draftSearchSourceCodeContents
        || draftSearchDocumentContents
        || draftSearchDocumentProperties
        || draftSearchMediaMetadata
        || draftSearchEmbeddedGpsLocation
        || draftSearchUserExtendedAttributes
    readonly property bool advancedDraftValid:
        validExtractedInputSize(draftMaximumExtractedInputSizeMiB)
        && (!draftSearchEmbeddedGpsLocation
            || draftSearchMediaMetadata)
        && (!draftShowMatchedExcerpts || hasDraftExtractedSource)
    readonly property bool draftDirty:
        projectionInitialized
        && (draftEnabled !== trustedEnabled
            || !rootsEqual(draftRoots, trustedRoots)
            || draftIncludeHidden !== trustedIncludeHidden
            || draftFollowSymlinks !== trustedFollowSymlinks
            || draftIncludeNestedMounts !== trustedIncludeNestedMounts
            || draftAllowRemoteFilesystems !== trustedAllowRemoteFilesystems)
    readonly property bool advancedDraftDirty:
        advancedProjectionInitialized
        && (draftSearchTextAndMarkupContents
                !== trustedSearchTextAndMarkupContents
            || draftSearchSourceCodeContents
                !== trustedSearchSourceCodeContents
            || draftSearchDocumentContents
                !== trustedSearchDocumentContents
            || draftSearchDocumentProperties
                !== trustedSearchDocumentProperties
            || draftSearchMediaMetadata
                !== trustedSearchMediaMetadata
            || draftSearchEmbeddedGpsLocation
                !== trustedSearchEmbeddedGpsLocation
            || draftSearchUserExtendedAttributes
                !== trustedSearchUserExtendedAttributes
            || draftMaximumExtractedInputSizeMiB
                !== trustedMaximumExtractedInputSizeMiB
            || draftShowMatchedExcerpts
                !== trustedShowMatchedExcerpts)
    readonly property bool saveEnabled:
        controlsEnabled && draftDirty && draftValid
    readonly property bool advancedSaveEnabled:
        advancedControlsEnabled && advancedDraftDirty && advancedDraftValid
    readonly property bool resetEnabled:
        configAvailable && !operationBusy && pendingOperation.length === 0
        && pendingAdvancedOperation.length === 0
        && !externalChangeWhileEditing
        && !advancedExternalChangeWhileEditing
        && (trustedEnabled || trustedRoots.length > 0
            || trustedIncludeHidden || trustedFollowSymlinks
            || trustedIncludeNestedMounts
            || trustedAllowRemoteFilesystems
            || trustedSearchTextAndMarkupContents
            || trustedSearchSourceCodeContents
            || trustedSearchDocumentContents
            || trustedSearchDocumentProperties
            || trustedSearchMediaMetadata
            || trustedSearchEmbeddedGpsLocation
            || trustedSearchUserExtendedAttributes
            || trustedMaximumExtractedInputSizeMiB !== 5
            || trustedShowMatchedExcerpts
            || draftDirty || advancedDraftDirty)
    readonly property string draftIssue: {
        const rootsIssue = validateRoots(draftRoots);
        if (rootsIssue.length > 0)
            return rootsIssue;
        if (draftEnabled && draftRoots.length === 0)
            return qsTr("Choose at least one folder before enabling file and folder search.");
        return "";
    }
    readonly property string advancedDraftIssue: {
        if (!validExtractedInputSize(draftMaximumExtractedInputSizeMiB))
            return qsTr("Choose an extracted-file limit of 1, 5, 10, or 25 MiB.");
        if (draftSearchEmbeddedGpsLocation
                && !draftSearchMediaMetadata) {
            return qsTr("Embedded GPS location requires media metadata indexing.");
        }
        if (draftShowMatchedExcerpts && !hasDraftExtractedSource)
            return qsTr("Choose at least one searchable content or document-property source before showing matched excerpts.");
        return "";
    }

    signal saveRequested(bool enabled, var roots, bool includeHidden,
                         bool followSymlinks, bool includeNestedMounts,
                         bool allowRemoteFilesystems)
    signal saveIndexingRequested(bool searchTextAndMarkupContents,
                                 bool searchSourceCodeContents,
                                 bool searchDocumentContents,
                                 bool searchDocumentProperties,
                                 bool searchMediaMetadata,
                                 bool searchEmbeddedGpsLocation,
                                 bool searchUserExtendedAttributes,
                                 int maximumExtractedInputSizeMiB,
                                 bool showMatchedExcerpts)
    signal resetRequested()
    signal retryIndexRequested()
    signal rescanIndexRequested()
    signal rebuildIndexRequested()
    signal deleteIndexRequested()

    implicitWidth: 0
    spacing: root.compact ? 14 : 18

    function copyStringList(values) {
        const result = [];
        if (!values || typeof values.length !== "number")
            return result;
        for (let index = 0; index < values.length; ++index)
            result.push(String(values[index]));
        return result;
    }

    function copyRoots(values) {
        const result = [];
        if (!values || typeof values.length !== "number")
            return result;
        for (let index = 0; index < values.length; ++index) {
            const value = values[index];
            if (!value || typeof value !== "object")
                continue;
            result.push({
                path: value.path === undefined ? "" : String(value.path),
                excludedRelativePathPrefixes: copyStringList(
                    value.excludedRelativePathPrefixes
                )
            });
        }
        return result;
    }

    function stringListsEqual(left, right) {
        if (!left || !right || left.length !== right.length)
            return false;
        for (let index = 0; index < left.length; ++index) {
            if (String(left[index]) !== String(right[index]))
                return false;
        }
        return true;
    }

    function rootsEqual(left, right) {
        if (!left || !right || left.length !== right.length)
            return false;
        for (let index = 0; index < left.length; ++index) {
            if (String(left[index].path) !== String(right[index].path)
                    || !stringListsEqual(
                        left[index].excludedRelativePathPrefixes,
                        right[index].excludedRelativePathPrefixes)) {
                return false;
            }
        }
        return true;
    }

    function validExtractedInputSize(value) {
        const size = Number(value);
        return size === 1 || size === 5 || size === 10 || size === 25;
    }

    function extractedInputSizeIndex(value) {
        const size = Number(value);
        for (let index = 0; index < extractedInputSizeChoices.length;
                ++index) {
            if (extractedInputSizeChoices[index].value === size)
                return index;
        }
        return 1;
    }

    function baselineDefaultState() {
        return {
            enabled: false,
            roots: [],
            includeHidden: false,
            followSymlinks: false,
            includeNestedMounts: false,
            allowRemoteFilesystems: false
        };
    }

    function advancedDefaultState() {
        return {
            searchTextAndMarkupContents: false,
            searchSourceCodeContents: false,
            searchDocumentContents: false,
            searchDocumentProperties: false,
            searchMediaMetadata: false,
            searchEmbeddedGpsLocation: false,
            searchUserExtendedAttributes: false,
            maximumExtractedInputSizeMiB: 5,
            showMatchedExcerpts: false
        };
    }

    function authorityState() {
        return {
            enabled: authorityEnabled,
            roots: copyRoots(authorityRoots),
            includeHidden: authorityIncludeHidden,
            followSymlinks: authorityFollowSymlinks,
            includeNestedMounts: authorityIncludeNestedMounts,
            allowRemoteFilesystems: authorityAllowRemoteFilesystems
        };
    }

    function advancedAuthorityState() {
        return {
            searchTextAndMarkupContents:
                authoritySearchTextAndMarkupContents,
            searchSourceCodeContents: authoritySearchSourceCodeContents,
            searchDocumentContents: authoritySearchDocumentContents,
            searchDocumentProperties: authoritySearchDocumentProperties,
            searchMediaMetadata: authoritySearchMediaMetadata,
            searchEmbeddedGpsLocation: authoritySearchMediaMetadata
                && authoritySearchEmbeddedGpsLocation,
            searchUserExtendedAttributes:
                authoritySearchUserExtendedAttributes,
            maximumExtractedInputSizeMiB:
                Number(authorityMaximumExtractedInputSizeMiB),
            showMatchedExcerpts: authorityShowMatchedExcerpts
        };
    }

    function stateEquals(left, right) {
        return left && right
            && left.enabled === right.enabled
            && rootsEqual(left.roots, right.roots)
            && left.includeHidden === right.includeHidden
            && left.followSymlinks === right.followSymlinks
            && left.includeNestedMounts === right.includeNestedMounts
            && left.allowRemoteFilesystems === right.allowRemoteFilesystems;
    }

    function advancedStateEquals(left, right) {
        return left && right
            && left.searchTextAndMarkupContents
                === right.searchTextAndMarkupContents
            && left.searchSourceCodeContents
                === right.searchSourceCodeContents
            && left.searchDocumentContents === right.searchDocumentContents
            && left.searchDocumentProperties
                === right.searchDocumentProperties
            && left.searchMediaMetadata === right.searchMediaMetadata
            && left.searchEmbeddedGpsLocation
                === right.searchEmbeddedGpsLocation
            && left.searchUserExtendedAttributes
                === right.searchUserExtendedAttributes
            && Number(left.maximumExtractedInputSizeMiB)
                === Number(right.maximumExtractedInputSizeMiB)
            && left.showMatchedExcerpts === right.showMatchedExcerpts;
    }

    function draftState() {
        return {
            enabled: draftEnabled,
            roots: copyRoots(draftRoots),
            includeHidden: draftIncludeHidden,
            followSymlinks: draftFollowSymlinks,
            includeNestedMounts: draftIncludeNestedMounts,
            allowRemoteFilesystems: draftAllowRemoteFilesystems
        };
    }

    function advancedDraftState() {
        return {
            searchTextAndMarkupContents: draftSearchTextAndMarkupContents,
            searchSourceCodeContents: draftSearchSourceCodeContents,
            searchDocumentContents: draftSearchDocumentContents,
            searchDocumentProperties: draftSearchDocumentProperties,
            searchMediaMetadata: draftSearchMediaMetadata,
            searchEmbeddedGpsLocation: draftSearchEmbeddedGpsLocation,
            searchUserExtendedAttributes:
                draftSearchUserExtendedAttributes,
            maximumExtractedInputSizeMiB:
                Number(draftMaximumExtractedInputSizeMiB),
            showMatchedExcerpts: draftShowMatchedExcerpts
        };
    }

    function acceptAuthority(state) {
        trustedEnabled = state.enabled;
        trustedRoots = copyRoots(state.roots);
        trustedIncludeHidden = state.includeHidden;
        trustedFollowSymlinks = state.followSymlinks;
        trustedIncludeNestedMounts = state.includeNestedMounts;
        trustedAllowRemoteFilesystems = state.allowRemoteFilesystems;
        draftEnabled = state.enabled;
        draftRoots = copyRoots(state.roots);
        draftIncludeHidden = state.includeHidden;
        draftFollowSymlinks = state.followSymlinks;
        draftIncludeNestedMounts = state.includeNestedMounts;
        draftAllowRemoteFilesystems = state.allowRemoteFilesystems;
        pendingExternalState = null;
        externalChangeWhileEditing = false;
        projectionInitialized = true;
        localOperationError = "";
    }

    function acceptAdvancedAuthority(state) {
        trustedSearchTextAndMarkupContents =
            state.searchTextAndMarkupContents;
        trustedSearchSourceCodeContents = state.searchSourceCodeContents;
        trustedSearchDocumentContents = state.searchDocumentContents;
        trustedSearchDocumentProperties = state.searchDocumentProperties;
        trustedSearchMediaMetadata = state.searchMediaMetadata;
        trustedSearchEmbeddedGpsLocation = state.searchEmbeddedGpsLocation;
        trustedSearchUserExtendedAttributes =
            state.searchUserExtendedAttributes;
        trustedMaximumExtractedInputSizeMiB =
            Number(state.maximumExtractedInputSizeMiB);
        trustedShowMatchedExcerpts = state.showMatchedExcerpts;
        draftSearchTextAndMarkupContents =
            state.searchTextAndMarkupContents;
        draftSearchSourceCodeContents = state.searchSourceCodeContents;
        draftSearchDocumentContents = state.searchDocumentContents;
        draftSearchDocumentProperties = state.searchDocumentProperties;
        draftSearchMediaMetadata = state.searchMediaMetadata;
        draftSearchEmbeddedGpsLocation = state.searchEmbeddedGpsLocation;
        draftSearchUserExtendedAttributes =
            state.searchUserExtendedAttributes;
        draftMaximumExtractedInputSizeMiB =
            Number(state.maximumExtractedInputSizeMiB);
        draftShowMatchedExcerpts = state.showMatchedExcerpts;
        pendingExternalAdvancedState = null;
        advancedExternalChangeWhileEditing = false;
        advancedProjectionInitialized = true;
        advancedLocalOperationError = "";
    }

    function synchronizeAuthority() {
        const incoming = authorityState();
        if (!projectionInitialized) {
            acceptAuthority(incoming);
            return;
        }
        const trusted = {
            enabled: trustedEnabled,
            roots: trustedRoots,
            includeHidden: trustedIncludeHidden,
            followSymlinks: trustedFollowSymlinks,
            includeNestedMounts: trustedIncludeNestedMounts,
            allowRemoteFilesystems: trustedAllowRemoteFilesystems
        };
        if (stateEquals(incoming, trusted))
            return;
        if (pendingOperation === "reset") {
            if (!stateEquals(incoming, baselineDefaultState()))
                return;
            acceptAuthority(incoming);
            pendingOperation = "";
            pendingOperationObservedBusy = false;
            return;
        }
        if (pendingOperation === "save"
                && stateEquals(incoming, draftState())) {
            acceptAuthority(incoming);
            pendingOperation = "";
            pendingOperationObservedBusy = false;
            return;
        }
        if (draftDirty || externalChangeWhileEditing) {
            pendingExternalState = incoming;
            externalChangeWhileEditing = true;
            return;
        }
        acceptAuthority(incoming);
    }

    function synchronizeAdvancedAuthority() {
        const incoming = advancedAuthorityState();
        if (!advancedProjectionInitialized) {
            acceptAdvancedAuthority(incoming);
            return;
        }
        const trusted = {
            searchTextAndMarkupContents:
                trustedSearchTextAndMarkupContents,
            searchSourceCodeContents: trustedSearchSourceCodeContents,
            searchDocumentContents: trustedSearchDocumentContents,
            searchDocumentProperties: trustedSearchDocumentProperties,
            searchMediaMetadata: trustedSearchMediaMetadata,
            searchEmbeddedGpsLocation: trustedSearchEmbeddedGpsLocation,
            searchUserExtendedAttributes:
                trustedSearchUserExtendedAttributes,
            maximumExtractedInputSizeMiB:
                trustedMaximumExtractedInputSizeMiB,
            showMatchedExcerpts: trustedShowMatchedExcerpts
        };
        if (advancedStateEquals(incoming, trusted))
            return;
        if (pendingAdvancedOperation === "reset") {
            if (!advancedStateEquals(incoming, advancedDefaultState()))
                return;
            acceptAdvancedAuthority(incoming);
            pendingAdvancedOperation = "";
            pendingAdvancedOperationObservedBusy = false;
            return;
        }
        if (pendingAdvancedOperation === "save"
                && advancedStateEquals(incoming, advancedDraftState())) {
            acceptAdvancedAuthority(incoming);
            pendingAdvancedOperation = "";
            pendingAdvancedOperationObservedBusy = false;
            return;
        }
        if (advancedDraftDirty || advancedExternalChangeWhileEditing) {
            pendingExternalAdvancedState = incoming;
            advancedExternalChangeWhileEditing = true;
            return;
        }
        acceptAdvancedAuthority(incoming);
    }

    function scheduleAuthoritySync() {
        Qt.callLater(synchronizeAuthority);
    }

    function scheduleAdvancedAuthoritySync() {
        Qt.callLater(synchronizeAdvancedAuthority);
    }

    function loadExternalState() {
        if (externalChangeWhileEditing && pendingExternalState)
            acceptAuthority(pendingExternalState);
        if (advancedExternalChangeWhileEditing
                && pendingExternalAdvancedState) {
            acceptAdvancedAuthority(pendingExternalAdvancedState);
        }
    }

    function keepDraftAgainstExternal() {
        if (externalChangeWhileEditing && pendingExternalState) {
            const incoming = pendingExternalState;
            trustedEnabled = incoming.enabled;
            trustedRoots = copyRoots(incoming.roots);
            trustedIncludeHidden = incoming.includeHidden;
            trustedFollowSymlinks = incoming.followSymlinks;
            trustedIncludeNestedMounts = incoming.includeNestedMounts;
            trustedAllowRemoteFilesystems = incoming.allowRemoteFilesystems;
            pendingExternalState = null;
            externalChangeWhileEditing = false;
            localOperationError = "";
        }
        if (advancedExternalChangeWhileEditing
                && pendingExternalAdvancedState) {
            const advancedIncoming = pendingExternalAdvancedState;
            trustedSearchTextAndMarkupContents =
                advancedIncoming.searchTextAndMarkupContents;
            trustedSearchSourceCodeContents =
                advancedIncoming.searchSourceCodeContents;
            trustedSearchDocumentContents =
                advancedIncoming.searchDocumentContents;
            trustedSearchDocumentProperties =
                advancedIncoming.searchDocumentProperties;
            trustedSearchMediaMetadata =
                advancedIncoming.searchMediaMetadata;
            trustedSearchEmbeddedGpsLocation =
                advancedIncoming.searchEmbeddedGpsLocation;
            trustedSearchUserExtendedAttributes =
                advancedIncoming.searchUserExtendedAttributes;
            trustedMaximumExtractedInputSizeMiB = Number(
                advancedIncoming.maximumExtractedInputSizeMiB
            );
            trustedShowMatchedExcerpts =
                advancedIncoming.showMatchedExcerpts;
            pendingExternalAdvancedState = null;
            advancedExternalChangeWhileEditing = false;
            advancedLocalOperationError = "";
        }
    }

    function pathTextUtf8Size(value) {
        const text = String(value);
        let size = 0;
        for (let index = 0; index < text.length; ++index) {
            const code = text.charCodeAt(index);
            if (code < 32 || (code >= 127 && code <= 159))
                return -1;
            if (code >= 0xD800 && code <= 0xDBFF) {
                const next = text.charCodeAt(++index);
                if (!(next >= 0xDC00 && next <= 0xDFFF))
                    return -1;
                size += 4;
            } else if (code >= 0xDC00 && code <= 0xDFFF) {
                return -1;
            } else {
                size += code < 128 ? 1 : code < 2048 ? 2 : 3;
            }
        }
        return size;
    }

    function normalizedRootPath(value) {
        const text = String(value);
        if (!text.startsWith("/") || pathTextUtf8Size(text) < 0)
            return "";
        const components = [];
        for (const component of text.split("/")) {
            if (component.length === 0 || component === ".")
                continue;
            if (component === "..")
                components.pop();
            else
                components.push(component);
        }
        return "/" + components.join("/");
    }

    function validateExclusion(value) {
        const text = String(value);
        if (text.length === 0)
            return qsTr("Enter a root-relative path prefix.");
        if (text.startsWith("/") || text.endsWith("/")
                || text.includes("//")) {
            return qsTr("Use a relative path without leading, trailing, or repeated slashes.");
        }
        const components = text.split("/");
        for (const component of components) {
            if (component.length === 0 || component === "."
                    || component === "..") {
                return qsTr("Dot and parent-directory path components are not allowed.");
            }
        }
        const bytes = pathTextUtf8Size(text);
        if (bytes < 0)
            return qsTr("Use valid Unicode text without control characters.");
        if (bytes > 32 * 1024)
            return qsTr("An exclusion may use no more than 32 KiB of UTF-8 text.");
        return "";
    }

    function validateRoots(values) {
        if (!values || typeof values.length !== "number")
            return qsTr("The selected folders are invalid.");
        if (values.length > 64)
            return qsTr("Choose no more than 64 folders.");
        const seenRoots = Object.create(null);
        let textBytes = 0;
        for (let rootIndex = 0; rootIndex < values.length; ++rootIndex) {
            const path = normalizedRootPath(values[rootIndex].path);
            if (path.length === 0)
                return qsTr("Every selected folder must use an absolute path with valid Unicode text and no control characters.");
            if (seenRoots[path] === true)
                return qsTr("Each selected folder may appear only once.");
            seenRoots[path] = true;
            textBytes += pathTextUtf8Size(path);
            const exclusions = values[rootIndex].excludedRelativePathPrefixes;
            if (!exclusions || exclusions.length > 256)
                return qsTr("A folder may have no more than 256 exclusions.");
            const seenExclusions = Object.create(null);
            for (let exclusionIndex = 0;
                    exclusionIndex < exclusions.length; ++exclusionIndex) {
                const exclusion = String(exclusions[exclusionIndex]);
                const issue = validateExclusion(exclusion);
                if (issue.length > 0)
                    return issue;
                if (seenExclusions[exclusion] === true)
                    return qsTr("An exclusion may appear only once per folder.");
                seenExclusions[exclusion] = true;
                textBytes += pathTextUtf8Size(exclusion);
            }
        }
        if (textBytes > 64 * 1024)
            return qsTr("Selected folders and exclusions may use no more than 64 KiB of UTF-8 text in total.");
        return "";
    }

    function folderUrlToPath(value) {
        const url = String(value);
        if (!url.startsWith("file:///"))
            return "";
        try {
            return normalizedRootPath(decodeURIComponent(url.slice(7)));
        } catch (error) {
            return "";
        }
    }

    function addRootPath(pathValue) {
        const path = normalizedRootPath(pathValue);
        if (!controlsEnabled)
            return false;
        if (path.length === 0) {
            localOperationError = qsTr("Choose an absolute folder path with valid Unicode text and no control characters.");
            return false;
        }
        if (draftRoots.length >= 64) {
            localOperationError = qsTr("The 64-folder limit has been reached.");
            return false;
        }
        for (const candidate of draftRoots) {
            if (String(candidate.path) === path) {
                localOperationError = qsTr("That folder is already selected.");
                return false;
            }
        }
        const next = copyRoots(draftRoots);
        next.push({path: path, excludedRelativePathPrefixes: []});
        const issue = validateRoots(next);
        if (issue.length > 0) {
            localOperationError = issue;
            return false;
        }
        draftRoots = next;
        localOperationError = "";
        return true;
    }

    function removeRoot(index) {
        if (!controlsEnabled || index < 0 || index >= draftRoots.length)
            return;
        const next = copyRoots(draftRoots);
        next.splice(index, 1);
        draftRoots = next;
        if (draftRoots.length === 0)
            draftEnabled = false;
        localOperationError = "";
    }

    function moveRoot(fromIndex, toIndex) {
        if (!controlsEnabled || fromIndex < 0 || toIndex < 0
                || fromIndex >= draftRoots.length
                || toIndex >= draftRoots.length || fromIndex === toIndex) {
            return;
        }
        const next = copyRoots(draftRoots);
        const moved = next.splice(fromIndex, 1)[0];
        next.splice(toIndex, 0, moved);
        draftRoots = next;
        localOperationError = "";
    }

    function addExclusion(rootIndex, value) {
        if (!controlsEnabled || rootIndex < 0
                || rootIndex >= draftRoots.length) {
            return false;
        }
        const text = String(value);
        const issue = validateExclusion(text);
        if (issue.length > 0) {
            localOperationError = issue;
            return false;
        }
        const next = copyRoots(draftRoots);
        const exclusions = copyStringList(
            next[rootIndex].excludedRelativePathPrefixes
        );
        if (exclusions.includes(text)) {
            localOperationError = qsTr("That exclusion is already listed for this folder.");
            return false;
        }
        if (exclusions.length >= 256) {
            localOperationError = qsTr("The 256-exclusion limit has been reached for this folder.");
            return false;
        }
        exclusions.push(text);
        next[rootIndex].excludedRelativePathPrefixes = exclusions;
        const rootsIssue = validateRoots(next);
        if (rootsIssue.length > 0) {
            localOperationError = rootsIssue;
            return false;
        }
        draftRoots = next;
        localOperationError = "";
        return true;
    }

    function removeExclusion(rootIndex, exclusionIndex) {
        if (!controlsEnabled || rootIndex < 0
                || rootIndex >= draftRoots.length) {
            return;
        }
        const next = copyRoots(draftRoots);
        const exclusions = copyStringList(
            next[rootIndex].excludedRelativePathPrefixes
        );
        if (exclusionIndex < 0 || exclusionIndex >= exclusions.length)
            return;
        exclusions.splice(exclusionIndex, 1);
        next[rootIndex].excludedRelativePathPrefixes = exclusions;
        draftRoots = next;
        localOperationError = "";
    }

    function submitSave() {
        if (!saveEnabled)
            return;
        pendingOperation = "save";
        pendingOperationObservedBusy = false;
        localOperationError = "";
        saveRequested(draftEnabled, copyRoots(draftRoots),
            draftIncludeHidden, draftFollowSymlinks,
            draftIncludeNestedMounts, draftAllowRemoteFilesystems);
    }

    function submitIndexingSave() {
        if (!advancedSaveEnabled)
            return;
        pendingAdvancedOperation = "save";
        pendingAdvancedOperationObservedBusy = false;
        advancedLocalOperationError = "";
        saveIndexingRequested(
            draftSearchTextAndMarkupContents,
            draftSearchSourceCodeContents,
            draftSearchDocumentContents,
            draftSearchDocumentProperties,
            draftSearchMediaMetadata,
            draftSearchEmbeddedGpsLocation,
            draftSearchUserExtendedAttributes,
            draftMaximumExtractedInputSizeMiB,
            draftShowMatchedExcerpts
        );
    }

    function setMediaMetadataDraft(value) {
        if (!advancedControlsEnabled)
            return;
        draftSearchMediaMetadata = Boolean(value);
        if (!draftSearchMediaMetadata)
            draftSearchEmbeddedGpsLocation = false;
    }

    function setEmbeddedGpsLocationDraft(value) {
        if (!advancedControlsEnabled || !draftSearchMediaMetadata) {
            draftSearchEmbeddedGpsLocation = false;
            return;
        }
        draftSearchEmbeddedGpsLocation = Boolean(value);
    }

    function submitReset() {
        if (!resetEnabled)
            return;
        pendingOperation = "reset";
        pendingOperationObservedBusy = false;
        pendingAdvancedOperation = "reset";
        pendingAdvancedOperationObservedBusy = false;
        localOperationError = "";
        advancedLocalOperationError = "";
        resetRequested();
    }

    onAuthorityEnabledChanged: scheduleAuthoritySync()
    onAuthorityRootsChanged: scheduleAuthoritySync()
    onAuthorityIncludeHiddenChanged: scheduleAuthoritySync()
    onAuthorityFollowSymlinksChanged: scheduleAuthoritySync()
    onAuthorityIncludeNestedMountsChanged: scheduleAuthoritySync()
    onAuthorityAllowRemoteFilesystemsChanged: scheduleAuthoritySync()
    onAuthoritySearchTextAndMarkupContentsChanged:
        scheduleAdvancedAuthoritySync()
    onAuthoritySearchSourceCodeContentsChanged:
        scheduleAdvancedAuthoritySync()
    onAuthoritySearchDocumentContentsChanged:
        scheduleAdvancedAuthoritySync()
    onAuthoritySearchDocumentPropertiesChanged:
        scheduleAdvancedAuthoritySync()
    onAuthoritySearchMediaMetadataChanged:
        scheduleAdvancedAuthoritySync()
    onAuthoritySearchEmbeddedGpsLocationChanged:
        scheduleAdvancedAuthoritySync()
    onAuthoritySearchUserExtendedAttributesChanged:
        scheduleAdvancedAuthoritySync()
    onAuthorityMaximumExtractedInputSizeMiBChanged:
        scheduleAdvancedAuthoritySync()
    onAuthorityShowMatchedExcerptsChanged:
        scheduleAdvancedAuthoritySync()
    onOperationBusyChanged: {
        if (pendingOperation.length > 0) {
            if (operationBusy) {
                pendingOperationObservedBusy = true;
            } else if (pendingOperationObservedBusy) {
                operationSettlement.restart();
            }
        }
        if (pendingAdvancedOperation.length > 0) {
            if (operationBusy) {
                pendingAdvancedOperationObservedBusy = true;
            } else if (pendingAdvancedOperationObservedBusy) {
                advancedOperationSettlement.restart();
            }
        }
    }
    onOperationErrorTextChanged: {
        if (pendingOperation.length > 0 && operationErrorText.length > 0) {
            localOperationError = operationErrorText;
            pendingOperation = "";
            pendingOperationObservedBusy = false;
            if (pendingAdvancedOperation === "reset") {
                advancedLocalOperationError = operationErrorText;
                pendingAdvancedOperation = "";
                pendingAdvancedOperationObservedBusy = false;
            }
        }
    }
    onIndexingOperationErrorTextChanged: {
        if (pendingAdvancedOperation.length > 0
                && indexingOperationErrorText.length > 0) {
            advancedLocalOperationError = indexingOperationErrorText;
            pendingAdvancedOperation = "";
            pendingAdvancedOperationObservedBusy = false;
        }
    }

    Component.onCompleted: {
        synchronizeAuthority();
        synchronizeAdvancedAuthority();
    }

    Timer {
        id: operationSettlement

        interval: 350
        onTriggered: {
            if (root.pendingOperation.length === 0)
                return;
            const incoming = root.authorityState();
            const expected = root.pendingOperation === "reset"
                ? root.baselineDefaultState() : root.draftState();
            if (root.stateEquals(incoming, expected)) {
                root.acceptAuthority(incoming);
            } else {
                root.localOperationError = root.pendingOperation === "reset"
                    ? qsTr("The Settings service finished without restoring the folder and traversal defaults. Try again.")
                    : qsTr("The Settings service finished without publishing the updated folder and traversal settings. Try again.");
            }
            root.pendingOperation = "";
            root.pendingOperationObservedBusy = false;
        }
    }

    Timer {
        id: advancedOperationSettlement

        interval: 350
        onTriggered: {
            if (root.pendingAdvancedOperation.length === 0)
                return;
            const incoming = root.advancedAuthorityState();
            const expected = root.pendingAdvancedOperation === "reset"
                ? root.advancedDefaultState() : root.advancedDraftState();
            if (root.advancedStateEquals(incoming, expected)) {
                root.acceptAdvancedAuthority(incoming);
            } else {
                root.advancedLocalOperationError =
                    root.pendingAdvancedOperation === "reset"
                    ? qsTr("The Settings service finished without restoring the content-indexing defaults. Try again.")
                    : qsTr("The Settings service finished without publishing the updated content-indexing options. Try again.");
            }
            root.pendingAdvancedOperation = "";
            root.pendingAdvancedOperationObservedBusy = false;
        }
    }

    SearchdFilesystemStatusCard {
        id: lifecycleCard

        Layout.fillWidth: true
        Layout.minimumWidth: 0
        lifecycleStatus: root.lifecycleStatus
        errorCode: root.lifecycleErrorCode
        configRevision: root.lifecycleConfigRevision
        generation: root.lifecycleGeneration
        indexedFiles: root.lifecycleIndexedFiles
        indexedFolders: root.lifecycleIndexedFolders
        indexedContentFiles: root.lifecycleIndexedContentFiles
        indexedMetadataFiles: root.lifecycleIndexedMetadataFiles
        indexSizeBytes: root.lifecycleIndexSizeBytes
        lastSuccessMilliseconds:
            root.lifecycleLastSuccessMilliseconds
        skippedCounts: root.lifecycleSkippedCounts
        configuredRoots: root.authorityRoots
        rootHealthConfigurationCurrent: root.configAvailable
            && root.authorityRevisionToken === String(root.lifecycleConfigRevision)
        rootHealthRows: root.lifecycleRootHealth
        resultsEnabled: root.lifecycleResultsEnabled
        configuredEnabled: root.authorityEnabled
        configuredRootCount: root.authorityRoots
            && typeof root.authorityRoots.length === "number"
            ? root.authorityRoots.length : 0
        maintenancePending: root.maintenancePending
        maintenanceAction: root.maintenanceAction
        maintenanceStatus: root.maintenanceStatus
        maintenanceErrorText: root.maintenanceErrorText
        compact: root.compact
        animationsEnabled: root.animationsEnabled

        onRetryRequested: root.retryIndexRequested()
        onRescanRequested: root.rescanIndexRequested()
        onRebuildRequested: root.rebuildIndexRequested()
        onDeleteRequested: root.deleteIndexRequested()
    }

    Frame {
        objectName: "searchdFilesystemConsentCard"
        Layout.fillWidth: true
        padding: root.compact ? 16 : 20

        background: Rectangle {
            radius: 18
            color: ShellTheme.card
            border.width: 1
            border.color: root.draftEnabled
                ? ShellTheme.primary : ShellTheme.outline
        }

        ColumnLayout {
            anchors.fill: parent
            spacing: 12

            SettingsToggleRow {
                Layout.fillWidth: true
                title: qsTr("Search files and folders")
                description: root.draftRoots.length === 0
                    ? qsTr("Choose a folder first. Searchd never assumes your whole home folder.")
                    : qsTr("Build and maintain a private local name index for only the selected folders.")
                checked: root.draftEnabled
                enabled: root.controlsEnabled && root.draftRoots.length > 0
                controlObjectName: "searchdFilesystemEnabled"
                accessibleName: qsTr("Search selected files and folders")
                onValueModified: value => root.draftEnabled = value
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: baselineCopy.implicitHeight + 24
                radius: 12
                color: ShellTheme.infoContainer
                border.width: 1
                border.color: ShellTheme.infoOutline

                Label {
                    id: baselineCopy
                    anchors {
                        left: parent.left
                        right: parent.right
                        verticalCenter: parent.verticalCenter
                        margins: 12
                    }
                    text: qsTr("The baseline index stores each name, relative parent folder, file-or-folder type, size, modification time, selected-root identity, and exclusion policy. It stays on this device.")
                    color: ShellTheme.infoContainerForeground
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                }
            }
        }
    }

    Frame {
        objectName: "searchdFilesystemConflictBanner"
        Layout.fillWidth: true
        visible: root.externalChangeWhileEditing
            || root.advancedExternalChangeWhileEditing
        padding: 16

        background: Rectangle {
            radius: 14
            color: ShellTheme.errorContainer
            border.width: 1
            border.color: ShellTheme.errorOutline
        }

        GridLayout {
            anchors.fill: parent
            columns: root.compact ? 1 : 3
            columnSpacing: 10
            rowSpacing: 10

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 3

                Label {
                    Layout.fillWidth: true
                    text: qsTr("File-search settings changed elsewhere")
                    color: ShellTheme.errorContainerForeground
                    font.weight: Font.DemiBold
                    wrapMode: Text.Wrap
                }

                Label {
                    Layout.fillWidth: true
                    text: qsTr("Your local folder, traversal, and content-indexing drafts are preserved. Load the newer saved values or keep your drafts against that new baseline.")
                    color: ShellTheme.errorContainerForeground
                    wrapMode: Text.Wrap
                }
            }

            Button {
                objectName: "keepSearchdFilesystemDraftButton"
                text: qsTr("Keep draft")
                onClicked: root.keepDraftAgainstExternal()
            }

            Button {
                objectName: "loadSearchdFilesystemExternalButton"
                text: qsTr("Load newer")
                onClicked: root.loadExternalState()
            }
        }
    }

    Frame {
        objectName: "searchdFilesystemErrorBanner"
        Layout.fillWidth: true
        visible: root.draftIssue.length > 0
            || root.localOperationError.length > 0
            || root.advancedDraftIssue.length > 0
            || root.advancedLocalOperationError.length > 0
        padding: 16

        background: Rectangle {
            radius: 14
            color: ShellTheme.errorContainer
            border.width: 1
            border.color: ShellTheme.errorOutline
        }

        Label {
            anchors.fill: parent
            text: root.draftIssue.length > 0
                ? root.draftIssue
                : root.advancedDraftIssue.length > 0
                    ? root.advancedDraftIssue
                    : root.localOperationError.length > 0
                        ? root.localOperationError
                        : root.advancedLocalOperationError
            color: ShellTheme.errorContainerForeground
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }
    }

    Frame {
        objectName: "searchdFilesystemRootsCard"
        Layout.fillWidth: true
        padding: root.compact ? 16 : 20

        background: Rectangle {
            radius: 18
            color: ShellTheme.card
            border.width: 1
            border.color: ShellTheme.outline
        }

        ColumnLayout {
            anchors.fill: parent
            spacing: 14

            GridLayout {
                Layout.fillWidth: true
                columns: root.compact ? 1 : 2
                columnSpacing: 12
                rowSpacing: 8

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 3

                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Selected folders")
                        color: ShellTheme.onSurface
                        font.pixelSize: 18
                        font.weight: Font.DemiBold
                        wrapMode: Text.Wrap
                        Accessible.role: Accessible.Heading
                        Accessible.name: text
                    }

                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Order is preserved. Choose narrow roots and exclude private repositories, build trees, or other sensitive paths.")
                        color: ShellTheme.onSurfaceMuted
                        font.pixelSize: 12
                        wrapMode: Text.Wrap
                    }
                }

                Button {
                    objectName: "addSearchdFilesystemRootButton"
                    Layout.alignment: root.compact
                        ? Qt.AlignLeft : Qt.AlignRight
                    text: qsTr("Add folder")
                    implicitHeight: Math.max(44, implicitContentHeight
                        + topPadding + bottomPadding)
                    enabled: root.controlsEnabled
                        && root.draftRoots.length < 64
                    Accessible.name: qsTr("Add a folder to Searchd")
                    onClicked: folderDialog.open()
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 10

                Repeater {
                    model: root.draftRoots

                    delegate: Frame {
                        id: rootRow

                        required property int index
                        required property var modelData
                        objectName: "searchdFilesystemRoot-" + index
                        Layout.fillWidth: true
                        padding: 12

                        background: Rectangle {
                            radius: 14
                            color: ShellTheme.well
                            border.width: 1
                            border.color: ShellTheme.outline
                        }

                        ColumnLayout {
                            anchors.fill: parent
                            spacing: 10

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8

                                Label {
                                    text: String(rootRow.index + 1)
                                    color: ShellTheme.primary
                                    font.weight: Font.DemiBold
                                }

                                Label {
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    text: String(rootRow.modelData.path)
                                    color: ShellTheme.onSurface
                                    font.weight: Font.DemiBold
                                    elide: Text.ElideMiddle
                                    textFormat: Text.PlainText
                                    Accessible.name: qsTr("Selected folder %1: %2")
                                        .arg(rootRow.index + 1).arg(text)
                                }

                                Button {
                                    objectName: "moveSearchdFilesystemRootUp-"
                                        + rootRow.index
                                    text: "↑"
                                    implicitWidth: 40
                                    implicitHeight: 40
                                    enabled: root.controlsEnabled
                                        && rootRow.index > 0
                                    Accessible.name: qsTr("Move selected folder earlier")
                                    onClicked: root.moveRoot(
                                        rootRow.index, rootRow.index - 1
                                    )
                                }

                                Button {
                                    objectName: "moveSearchdFilesystemRootDown-"
                                        + rootRow.index
                                    text: "↓"
                                    implicitWidth: 40
                                    implicitHeight: 40
                                    enabled: root.controlsEnabled
                                        && rootRow.index
                                            < root.draftRoots.length - 1
                                    Accessible.name: qsTr("Move selected folder later")
                                    onClicked: root.moveRoot(
                                        rootRow.index, rootRow.index + 1
                                    )
                                }

                                Button {
                                    objectName: "removeSearchdFilesystemRoot-"
                                        + rootRow.index
                                    text: "×"
                                    implicitWidth: 40
                                    implicitHeight: 40
                                    enabled: root.controlsEnabled
                                    Accessible.name: qsTr("Remove selected folder %1")
                                        .arg(rootRow.modelData.path)
                                    onClicked: root.removeRoot(rootRow.index)
                                }
                            }

                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Literal root-relative exclusions")
                                color: ShellTheme.onSurface
                                font.pixelSize: 12
                                font.weight: Font.DemiBold
                            }

                            Flow {
                                Layout.fillWidth: true
                                spacing: 7

                                Repeater {
                                    model: rootRow.modelData
                                        .excludedRelativePathPrefixes

                                    delegate: Button {
                                        required property int index
                                        required property string modelData
                                        objectName: "removeSearchdFilesystemExclusion-"
                                            + rootRow.index + "-" + index
                                        text: modelData + "  ×"
                                        enabled: root.controlsEnabled
                                        Accessible.name: qsTr("Remove exclusion %1")
                                            .arg(modelData)
                                        onClicked: root.removeExclusion(
                                            rootRow.index, index
                                        )
                                    }
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8

                                TextField {
                                    id: exclusionField

                                    objectName: "searchdFilesystemExclusionInput-"
                                        + rootRow.index
                                    Layout.fillWidth: true
                                    placeholderText: qsTr("Example: .git or projects/private")
                                    enabled: root.controlsEnabled
                                    maximumLength: 32768
                                    selectByMouse: true
                                    Accessible.name: qsTr("Root-relative exclusion for %1")
                                        .arg(rootRow.modelData.path)
                                    onAccepted: {
                                        if (root.addExclusion(
                                                rootRow.index, text)) {
                                            text = "";
                                        }
                                    }
                                }

                                Button {
                                    objectName: "addSearchdFilesystemExclusion-"
                                        + rootRow.index
                                    text: qsTr("Exclude")
                                    enabled: root.controlsEnabled
                                        && exclusionField.text.length > 0
                                    onClicked: {
                                        if (root.addExclusion(
                                                rootRow.index,
                                                exclusionField.text)) {
                                            exclusionField.text = "";
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                Frame {
                    objectName: "searchdFilesystemRootsEmptyState"
                    Layout.fillWidth: true
                    visible: root.draftRoots.length === 0
                    padding: 18

                    background: Rectangle {
                        radius: 14
                        color: ShellTheme.well
                        border.width: 1
                        border.color: ShellTheme.outline
                    }

                    Label {
                        anchors.fill: parent
                        text: qsTr("No folders selected. Searchd will not traverse or index your files.")
                        color: ShellTheme.onSurfaceMuted
                        wrapMode: Text.Wrap
                        horizontalAlignment: Text.AlignHCenter
                        Accessible.name: text
                    }
                }
            }
        }
    }

    Frame {
        objectName: "searchdFilesystemPrivacyCard"
        Layout.fillWidth: true
        padding: root.compact ? 16 : 20

        background: Rectangle {
            radius: 18
            color: ShellTheme.card
            border.width: 1
            border.color: ShellTheme.outline
        }

        ColumnLayout {
            anchors.fill: parent
            spacing: 14

            Label {
                Layout.fillWidth: true
                text: qsTr("Traversal and privacy")
                color: ShellTheme.onSurface
                font.pixelSize: 18
                font.weight: Font.DemiBold
                wrapMode: Text.Wrap
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }

            Label {
                Layout.fillWidth: true
                text: qsTr("These four choices are independent and stay off by default. Broader traversal can expose names and paths you did not intend to index.")
                color: ShellTheme.warning
                font.pixelSize: 12
                wrapMode: Text.Wrap
            }

            SettingsToggleRow {
                Layout.fillWidth: true
                title: qsTr("Include hidden items")
                description: qsTr("Include dot-prefixed files and folders beneath selected roots, including hidden repositories and configuration data.")
                checked: root.draftIncludeHidden
                enabled: root.controlsEnabled
                controlObjectName: "searchdFilesystemIncludeHidden"
                onValueModified: value => root.draftIncludeHidden = value
            }

            SettingsToggleRow {
                Layout.fillWidth: true
                title: qsTr("Follow symbolic links")
                description: qsTr("Follow links only while their resolved targets remain beneath the accepted root. Link loops are rejected.")
                checked: root.draftFollowSymlinks
                enabled: root.controlsEnabled
                controlObjectName: "searchdFilesystemFollowSymlinks"
                onValueModified: value => root.draftFollowSymlinks = value
            }

            SettingsToggleRow {
                Layout.fillWidth: true
                title: qsTr("Include nested mounted filesystems")
                description: qsTr("Cross into separate local filesystems mounted inside a selected root. This can make an index much larger.")
                checked: root.draftIncludeNestedMounts
                enabled: root.controlsEnabled
                controlObjectName: "searchdFilesystemIncludeNestedMounts"
                onValueModified: value =>
                    root.draftIncludeNestedMounts = value
            }

            SettingsToggleRow {
                Layout.fillWidth: true
                title: qsTr("Allow remote and network filesystems")
                description: qsTr("Permit traversal of remote mounts. This may reveal filenames to a network service and can be slow or unavailable.")
                checked: root.draftAllowRemoteFilesystems
                enabled: root.controlsEnabled
                controlObjectName: "searchdFilesystemAllowRemoteFilesystems"
                onValueModified: value =>
                    root.draftAllowRemoteFilesystems = value
            }
        }
    }

    Frame {
        objectName: "searchdFilesystemContentPrivacyCard"
        Layout.fillWidth: true
        padding: root.compact ? 16 : 20

        background: Rectangle {
            radius: 18
            color: ShellTheme.warningContainer
            border.width: 1
            border.color: ShellTheme.warningOutline
        }

        ColumnLayout {
            anchors.fill: parent
            spacing: 10

            Label {
                Layout.fillWidth: true
                text: qsTr("Content indexing is private and optional")
                color: ShellTheme.warningContainerForeground
                font.pixelSize: 18
                font.weight: Font.DemiBold
                wrapMode: Text.Wrap
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }

            Label {
                objectName: "searchdFilesystemContentPrivacyCopy"
                Layout.fillWidth: true
                text: qsTr("Every content and document-property source below is off by default. Enabling one reads eligible files only inside your selected roots and stores bounded extracted fields in Searchd's private local SQLite index. It increases CPU use, storage, and rebuild time; Searchd performs no OCR, macro or embedded-object execution, archive recursion, external XML fetch, cloud enrichment, network request, or telemetry.")
                color: ShellTheme.warningContainerForeground
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                Accessible.name: text
            }

            Label {
                Layout.fillWidth: true
                text: qsTr("Safe broadening, Rescan, and Rebuild create a replacement generation while current committed results remain searchable; newly eligible results appear only after it commits. Privacy-tightening changes take effect immediately, so affected fields are withheld while their replacement is built.")
                color: ShellTheme.warningContainerForeground
                font.pixelSize: 12
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
            }
        }
    }

    Frame {
        objectName: "searchdFilesystemContentCard"
        Layout.fillWidth: true
        padding: root.compact ? 16 : 20

        background: Rectangle {
            radius: 18
            color: ShellTheme.card
            border.width: 1
            border.color: root.hasDraftExtractedSource
                ? ShellTheme.primary : ShellTheme.outline
        }

        ColumnLayout {
            anchors.fill: parent
            spacing: 14

            Label {
                Layout.fillWidth: true
                text: qsTr("Searchable file contents")
                color: ShellTheme.onSurface
                font.pixelSize: 18
                font.weight: Font.DemiBold
                wrapMode: Text.Wrap
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }

            Label {
                Layout.fillWidth: true
                text: qsTr("Choose each source separately. Extensions are matched case-insensitively; unlisted files are never sniffed into an enabled type.")
                color: ShellTheme.onSurfaceMuted
                font.pixelSize: 12
                wrapMode: Text.Wrap
            }

            SettingsToggleRow {
                Layout.fillWidth: true
                title: qsTr("Text and markup contents")
                description: qsTr("Index readable text from exactly: .txt, .text, .md, .markdown, .csv, .tsv, .json, .xml, .html, .htm, and .xhtml.")
                checked: root.draftSearchTextAndMarkupContents
                enabled: root.advancedControlsEnabled
                controlObjectName:
                    "searchdFilesystemSearchTextAndMarkupContents"
                accessibleName: qsTr("Search text and markup contents")
                onValueModified: value =>
                    root.draftSearchTextAndMarkupContents = value
            }

            SettingsToggleRow {
                Layout.fillWidth: true
                title: qsTr("Source-code contents")
                description: qsTr("Index source text from the exact extension allowlist shown below. Configuration formats not listed there, including YAML and TOML, stay name-only.")
                checked: root.draftSearchSourceCodeContents
                enabled: root.advancedControlsEnabled
                controlObjectName:
                    "searchdFilesystemSearchSourceCodeContents"
                accessibleName: qsTr("Search source-code contents")
                onValueModified: value =>
                    root.draftSearchSourceCodeContents = value
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: sourceAllowlist.implicitHeight + 24
                radius: 12
                color: ShellTheme.well
                border.width: 1
                border.color: ShellTheme.outline

                Label {
                    id: sourceAllowlist

                    objectName: "searchdFilesystemSourceCodeAllowlist"
                    anchors {
                        left: parent.left
                        right: parent.right
                        verticalCenter: parent.verticalCenter
                        margins: 12
                    }
                    text: qsTr("Source-code extensions: .c, .h, .cc, .cpp, .cxx, .hh, .hpp, .hxx, .m, .mm, .cs, .java, .kt, .kts, .swift, .go, .rs, .zig, .py, .pyw, .rb, .php, .pl, .pm, .lua, .js, .jsx, .mjs, .cjs, .ts, .tsx, .qml, .sh, .bash, .zsh, .fish, .ps1, .css, .scss, .sass, .less, .sql, .cmake, .dart, .ex, .exs, .erl, .hrl, .clj, .cljs, .scala, .r, .jl, .vim, .asm, .s, .v, .sv, .vhd, and .vhdl.")
                    color: ShellTheme.onSurfaceMuted
                    font.pixelSize: 11
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    Accessible.name: text
                }
            }

            SettingsToggleRow {
                Layout.fillWidth: true
                title: qsTr("PDF, ODF, and OOXML document contents")
                description: qsTr("Index document text from exactly .pdf, .odt, .ods, .odp, .docx, .xlsx, and .pptx. Scanned-image PDFs are not OCRed; encrypted documents are skipped.")
                checked: root.draftSearchDocumentContents
                enabled: root.advancedControlsEnabled
                controlObjectName:
                    "searchdFilesystemSearchDocumentContents"
                accessibleName: qsTr("Search document contents")
                onValueModified: value =>
                    root.draftSearchDocumentContents = value
            }
        }
    }

    Frame {
        objectName: "searchdFilesystemDocumentDetailsCard"
        Layout.fillWidth: true
        padding: root.compact ? 16 : 20

        background: Rectangle {
            radius: 18
            color: ShellTheme.card
            border.width: 1
            border.color: ShellTheme.outline
        }

        ColumnLayout {
            anchors.fill: parent
            spacing: 14

            Label {
                Layout.fillWidth: true
                text: qsTr("Document properties and result details")
                color: ShellTheme.onSurface
                font.pixelSize: 18
                font.weight: Font.DemiBold
                wrapMode: Text.Wrap
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }

            SettingsToggleRow {
                Layout.fillWidth: true
                title: qsTr("Document title, author, subject, and keywords")
                description: qsTr("Index only those four embedded properties from .pdf, .odt, .ods, .odp, .docx, .xlsx, and .pptx. Other document properties are not stored or searched.")
                checked: root.draftSearchDocumentProperties
                enabled: root.advancedControlsEnabled
                controlObjectName:
                    "searchdFilesystemSearchDocumentProperties"
                accessibleName: qsTr("Search document properties")
                onValueModified: value =>
                    root.draftSearchDocumentProperties = value
            }

            SettingsSelectRow {
                Layout.fillWidth: true
                title: qsTr("Maximum extracted input size")
                description: root.hasDraftExtractedSource
                    ? qsTr("Skip each eligible file larger than this exact limit. The limit applies before extraction and does not change the source file.")
                    : qsTr("This per-file limit is retained but dormant until at least one content or document-property source is enabled.")
                model: [
                    qsTr("1 MiB per file"),
                    qsTr("5 MiB per file"),
                    qsTr("10 MiB per file"),
                    qsTr("25 MiB per file")
                ]
                currentIndex: root.extractedInputSizeIndex(
                    root.draftMaximumExtractedInputSizeMiB
                )
                enabled: root.advancedControlsEnabled
                controlWidth: root.compact ? 152 : 176
                controlObjectName:
                    "searchdFilesystemMaximumExtractedInputSizeMiB"
                accessibleName: qsTr("Maximum extracted file input size")
                onValueModified: index => {
                    if (index >= 0
                            && index < root.extractedInputSizeChoices.length) {
                        root.draftMaximumExtractedInputSizeMiB =
                            root.extractedInputSizeChoices[index].value;
                    }
                }
            }

            SettingsToggleRow {
                Layout.fillWidth: true
                title: qsTr("Show matched excerpts")
                description: root.hasDraftExtractedSource
                    ? qsTr("Show a bounded passage from the enabled extracted field that matched. This does not expose a path or contact a network service.")
                    : qsTr("Choose at least one content or document-property source first. Excerpts are off by default.")
                checked: root.draftShowMatchedExcerpts
                enabled: root.advancedControlsEnabled
                    && (root.hasDraftExtractedSource
                        || root.draftShowMatchedExcerpts)
                controlObjectName: "searchdFilesystemShowMatchedExcerpts"
                accessibleName: qsTr("Show matched excerpts in results")
                onValueModified: value =>
                    root.draftShowMatchedExcerpts = value
            }

            Label {
                objectName: "searchdFilesystemExcerptDependency"
                Layout.fillWidth: true
                visible: !root.hasDraftExtractedSource
                text: qsTr("Matched excerpts cannot be enabled without an extracted source. Names and operational fields remain searchable through the baseline index.")
                color: ShellTheme.onSurfaceMuted
                font.pixelSize: 12
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
            }
        }
    }

    Frame {
        objectName: "searchdFilesystemMetadataCard"
        Layout.fillWidth: true
        padding: root.compact ? 16 : 20

        background: Rectangle {
            radius: 18
            color: ShellTheme.card
            border.width: 1
            border.color: root.draftSearchEmbeddedGpsLocation
                ? ShellTheme.warningOutline : ShellTheme.outline
        }

        ColumnLayout {
            anchors.fill: parent
            spacing: 14

            Label {
                Layout.fillWidth: true
                text: qsTr("Media metadata, location, and file tags")
                color: ShellTheme.onSurface
                font.pixelSize: 18
                font.weight: Font.DemiBold
                wrapMode: Text.Wrap
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }

            Label {
                Layout.fillWidth: true
                text: qsTr("These sensitive sources are separate and stay off by default. They can reveal descriptions, people, projects, and places even when a filename does not.")
                color: ShellTheme.warning
                font.pixelSize: 12
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
            }

            SettingsToggleRow {
                Layout.fillWidth: true
                title: qsTr("Photo, music, and video metadata")
                description: qsTr("Index Searchd's curated EXIF, IPTC, and XMP descriptive photo fields plus curated audio and video tags from the exact media types shown below.")
                checked: root.draftSearchMediaMetadata
                enabled: root.advancedControlsEnabled
                controlObjectName: "searchdFilesystemSearchMediaMetadata"
                accessibleName: qsTr("Search media metadata")
                onValueModified: value =>
                    root.setMediaMetadataDraft(value)
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: mediaAllowlist.implicitHeight + 24
                radius: 12
                color: ShellTheme.well
                border.width: 1
                border.color: ShellTheme.outline

                Label {
                    id: mediaAllowlist

                    objectName: "searchdFilesystemMediaMetadataAllowlist"
                    anchors {
                        left: parent.left
                        right: parent.right
                        verticalCenter: parent.verticalCenter
                        margins: 12
                    }
                    text: qsTr("Media extension allowlist v1 — photo: .jpg, .jpeg, .tif, .tiff, .png, .webp; audio: .mp3, .flac, .ogg, .oga, .opus, .m4a, .wav; video: .mp4, .m4v, .mov, .mkv, .webm. Matching is case-insensitive; other media types stay name-only.")
                    color: ShellTheme.onSurfaceMuted
                    font.pixelSize: 11
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    Accessible.name: text
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: mediaFieldAllowlist.implicitHeight + 24
                radius: 12
                color: ShellTheme.well
                border.width: 1
                border.color: ShellTheme.outline

                Label {
                    id: mediaFieldAllowlist

                    objectName: "searchdFilesystemMediaMetadataFieldAllowlist"
                    anchors {
                        left: parent.left
                        right: parent.right
                        verticalCenter: parent.verticalCenter
                        margins: 12
                    }
                    text: qsTr("Metadata field allowlist v1: title, subtitle, description, comment, creator, album-artist, album, composer, genre, date, copyright, keywords, camera-make, camera-model, and lens. Location fields, used only when Embedded GPS location is on: location-name, city, state, country, gps-latitude, gps-longitude, and gps-altitude.")
                    color: ShellTheme.onSurfaceMuted
                    font.pixelSize: 11
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    Accessible.name: text
                }
            }

            SettingsToggleRow {
                Layout.fillWidth: true
                title: qsTr("Embedded GPS location")
                description: root.draftSearchMediaMetadata
                    ? qsTr("Also index embedded coordinates and location text from JPG/JPEG, TIFF, PNG, and WebP. This can reveal exactly where a photo was created.")
                    : qsTr("Enable photo, music, and video metadata first. Turning media metadata off also turns this location source off.")
                checked: root.draftSearchEmbeddedGpsLocation
                enabled: root.advancedControlsEnabled
                    && root.draftSearchMediaMetadata
                controlObjectName:
                    "searchdFilesystemSearchEmbeddedGpsLocation"
                accessibleName: qsTr("Search embedded GPS location")
                onValueModified: value =>
                    root.setEmbeddedGpsLocationDraft(value)
            }

            Rectangle {
                objectName: "searchdFilesystemGpsPrivacyWarning"
                Layout.fillWidth: true
                Layout.preferredHeight: gpsWarning.implicitHeight + 24
                visible: root.draftSearchEmbeddedGpsLocation
                radius: 12
                color: ShellTheme.warningContainer
                border.width: 1
                border.color: ShellTheme.warningOutline

                Label {
                    id: gpsWarning

                    anchors {
                        left: parent.left
                        right: parent.right
                        verticalCenter: parent.verticalCenter
                        margins: 12
                    }
                    text: qsTr("Location indexing is local, but the resulting coordinates and place text remain searchable in the private index. Select narrow roots and exclude folders containing sensitive media.")
                    color: ShellTheme.warningContainerForeground
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    Accessible.role: Accessible.AlertMessage
                    Accessible.name: text
                }
            }

            SettingsToggleRow {
                Layout.fillWidth: true
                title: qsTr("Textual user tags and extended attributes")
                description: qsTr("Index only bounded, valid text from the user.* extended-attribute namespace on files already authorized by the selected roots and traversal policy. System, security, trusted, and non-text values are excluded.")
                checked: root.draftSearchUserExtendedAttributes
                enabled: root.advancedControlsEnabled
                controlObjectName:
                    "searchdFilesystemSearchUserExtendedAttributes"
                accessibleName: qsTr("Search textual user extended attributes")
                onValueModified: value =>
                    root.draftSearchUserExtendedAttributes = value
            }
        }
    }

    Frame {
        id: extractionLimitsCard

        objectName: "searchdFilesystemExtractionLimitsCard"
        Layout.fillWidth: true
        padding: root.compact ? 16 : 20

        background: Rectangle {
            radius: 18
            color: ShellTheme.card
            border.width: 1
            border.color: ShellTheme.outline
        }

        ColumnLayout {
            anchors.fill: parent
            spacing: 10

            Label {
                Layout.fillWidth: true
                text: qsTr("Fixed local extraction limits")
                color: ShellTheme.onSurface
                font.pixelSize: 18
                font.weight: Font.DemiBold
                wrapMode: Text.Wrap
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }

            Label {
                Layout.fillWidth: true
                text: qsTr("These version-1 safety bounds are fixed rather than hidden tuning controls. Files exceeding a limit are truncated or skipped and reported in the lifecycle diagnostics.")
                color: ShellTheme.onSurfaceMuted
                font.pixelSize: 12
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                Accessible.name: text
            }

            Label {
                objectName: "searchdFilesystemDocumentExtractionLimits"
                Layout.fillWidth: true
                text: qsTr("Documents v1 — basename: 4,096 UTF-8 bytes; extracted text: 1,048,576 code units; each title, author, subject, or keywords value: 4,096 code units; PDF: 2,048 pages; archive entry: 8 MiB; expanded archive: 32 MiB; archive entries: 4,096 total and 512 relevant.")
                color: ShellTheme.onSurfaceMuted
                font.pixelSize: 11
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                Accessible.name: text
            }

            Label {
                objectName: "searchdFilesystemMediaExtractionLimits"
                Layout.fillWidth: true
                text: qsTr("Media types and fields v1 — each metadata value: 4,096 code units; each descriptive or location aggregate: 32,768 code units.")
                color: ShellTheme.onSurfaceMuted
                font.pixelSize: 11
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                Accessible.name: text
            }

            Label {
                objectName: "searchdFilesystemXattrExtractionLimits"
                Layout.fillWidth: true
                text: qsTr("Textual user attributes v1 — 64 attributes; name list: 16 KiB; each name: 255 bytes; each value: 4 KiB; values read per file: 64 KiB; flattened searchable text: 65,536 code units.")
                color: ShellTheme.onSurfaceMuted
                font.pixelSize: 11
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                Accessible.name: text
            }

            Label {
                objectName: "searchdFilesystemSharedExtractionLimits"
                Layout.fillWidth: true
                text: qsTr("Shared per-file extraction deadline: 2 seconds, including helper startup. Parsers run in supervised helpers limited to 512 MiB of address space and 8 MiB of output. Timeout, cancellation, or parser failure stops that helper without stopping Applications. Optional result excerpt: 240 code units. Excerpts and query text are never persisted.")
                color: ShellTheme.onSurfaceMuted
                font.pixelSize: 11
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                Accessible.name: text
            }
        }
    }

    Frame {
        objectName: "searchdFilesystemSaveBar"
        Layout.fillWidth: true
        padding: 16

        background: Rectangle {
            radius: 17
            color: ShellTheme.floating
            border.width: 1
            border.color: root.draftDirty || root.advancedDraftDirty
                ? ShellTheme.primary : ShellTheme.outline
        }

        GridLayout {
            anchors.fill: parent
            columns: root.compact ? 1 : 4
            columnSpacing: 10
            rowSpacing: 10

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2

                Label {
                    Layout.fillWidth: true
                    text: root.externalChangeWhileEditing
                            || root.advancedExternalChangeWhileEditing
                        ? qsTr("Review the newer file-search settings")
                        : root.pendingOperation.length > 0
                                || root.pendingAdvancedOperation.length > 0
                            ? qsTr("Saving file-search settings…")
                            : root.draftDirty && root.advancedDraftDirty
                                ? qsTr("Two file-search groups have unsaved changes")
                                : root.draftDirty
                                    ? qsTr("Folders and traversal have unsaved changes")
                                    : root.advancedDraftDirty
                                        ? qsTr("Content indexing has unsaved changes")
                                : qsTr("File-search settings are saved")
                    color: ShellTheme.onSurface
                    font.weight: Font.DemiBold
                    wrapMode: Text.Wrap
                }

                Label {
                    Layout.fillWidth: true
                    text: qsTr("Save folders and traversal together, and save content indexing as its own coherent group. Restore all defaults resets both groups in one operation.")
                    color: ShellTheme.onSurfaceMuted
                    font.pixelSize: 11
                    wrapMode: Text.Wrap
                }
            }

            Button {
                objectName: "resetSearchdFilesystemButton"
                text: qsTr("Restore all defaults")
                enabled: root.resetEnabled
                implicitHeight: Math.max(44, implicitContentHeight
                    + topPadding + bottomPadding)
                Accessible.description: qsTr("Turn file search off, clear every root and traversal choice, turn off every extracted source and matched excerpts, and restore the 5 MiB limit")
                onClicked: root.submitReset()
            }

            Button {
                id: saveButton

                objectName: "saveSearchdFilesystemButton"
                text: root.pendingOperation === "save"
                    ? qsTr("Saving…") : qsTr("Save folders")
                enabled: root.saveEnabled
                implicitHeight: Math.max(44, implicitContentHeight
                    + topPadding + bottomPadding)
                Accessible.description: qsTr("Save selected roots, exclusions, and traversal choices together")
                onClicked: root.submitSave()

                background: Rectangle {
                    radius: 11
                    color: saveButton.enabled
                        ? saveButton.down
                            ? ShellTheme.primaryContainer
                            : ShellTheme.primary
                        : ShellTheme.neutralButton
                    border.width: saveButton.activeFocus ? 2 : 0
                    border.color: ShellTheme.primary
                }

                contentItem: Label {
                    text: saveButton.text
                    color: saveButton.enabled
                        ? ShellTheme.primaryForeground
                        : ShellTheme.onSurfaceDisabled
                    font.weight: Font.DemiBold
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }

            Button {
                id: saveIndexingButton

                objectName: "saveSearchdFilesystemIndexingButton"
                text: root.pendingAdvancedOperation === "save"
                    ? qsTr("Saving…") : qsTr("Save content indexing")
                enabled: root.advancedSaveEnabled
                implicitHeight: Math.max(44, implicitContentHeight
                    + topPadding + bottomPadding)
                Accessible.description: qsTr("Save all extracted content, document property, media metadata, location, user extended-attribute, file-size, and matched-excerpt choices together")
                onClicked: root.submitIndexingSave()

                background: Rectangle {
                    radius: 11
                    color: saveIndexingButton.enabled
                        ? saveIndexingButton.down
                            ? ShellTheme.primaryContainer
                            : ShellTheme.primary
                        : ShellTheme.neutralButton
                    border.width: saveIndexingButton.activeFocus ? 2 : 0
                    border.color: ShellTheme.primary
                }

                contentItem: Label {
                    text: saveIndexingButton.text
                    color: saveIndexingButton.enabled
                        ? ShellTheme.primaryForeground
                        : ShellTheme.onSurfaceDisabled
                    font.weight: Font.DemiBold
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    wrapMode: Text.Wrap
                }
            }
        }
    }

    FolderDialog {
        id: folderDialog

        title: qsTr("Choose a folder for Searchd")
        onAccepted: root.addRootPath(root.folderUrlToPath(selectedFolder))
    }
}
