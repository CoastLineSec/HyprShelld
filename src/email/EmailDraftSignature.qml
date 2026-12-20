pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Templates as T
import "EmailSignatures.js" as Signatures

EmailButton {
    id: root

    required property T.TextArea editor
    required property var settings
    required property bool locked
    property bool automatic: false
    property bool applying: false
    property int start: 0
    property int length: 0
    property int quote: -1
    property string previous: ""
    readonly property bool onlySignature: length > 0 && length === editor.length
    readonly property var range: length ? {start, length, quote} : null
    signal problem(string detail)

    objectName: "emailDraftSignature"
    visible: length > 0 || !!settings?.text
    enabled: !locked && !editor.inputMethodComposing
    text: length ? qsTr("Remove signature") : qsTr("Insert signature")
    implicitWidth: contentItem.implicitWidth + horizontalPadding * 2 + 4
    horizontalPadding: 10
    onClicked: {
        const inserting = !length;
        if (apply(inserting ? settings : null)) {
            automatic = inserting;
            editor.forceActiveFocus(Qt.TabFocusReason);
        }
    }

    function initialize(draft) {
        const marker = draft.signatureRange;
        const response = ["reply", "replyAll", "forward"].includes(draft.fresh);
        automatic = !!marker || draft.revision === "0" || response;
        quote = marker?.quote ?? (response ? 0 : -1);
        if (marker) {
            start = marker.start;
            length = marker.length;
        }
        previous = editor.text;
        // Responses already include their signature in the first saved revision.
        // A saved or imported body is always authoritative when reopened.
        if (draft.revision === "0" && (!editor.length || draft.fresh === "mailto" || draft.fresh === "template"))
            selectSender(settings);
    }

    function selectSender(next) {
        if (!automatic)
            return true;
        return apply((quote < 0 ? next?.newMessages : next?.replies) ? next : null);
    }

    function apply(next) {
        const body = editor.text;
        const unsignedLength = body.length - length;
        const block = Signatures.format(next?.text);
        if (unsignedLength + block.length > 1024 * 1024) {
            problem(qsTr("There isn’t enough room for this signature. Shorten the message and try again."));
            return false;
        }
        const at = quote >= 0 && next?.placement === "beforeQuote" ? quote : unsignedLength;
        // Imported and manually edited text may already have this signature.
        if (!length && block && body.endsWith(block, quote < 0 ? body.length : quote)) {
            problem(qsTr("This signature is already in the message."));
            return false;
        }
        const cursor = editor.cursorPosition;
        const plainCursor = cursor > start ? Math.max(start, cursor - length) : cursor;
        applying = true;
        if (length && block && at === start) {
            editor.select(start, start + length);
            editor.cursorSelection.text = block;
        } else {
            if (length)
                editor.remove(start, start + length);
            if (block)
                editor.insert(at, block);
        }
        start = at;
        length = block.length;
        previous = editor.text;
        editor.cursorPosition = plainCursor > at ? plainCursor + length : plainCursor;
        applying = false;
        return true;
    }

    Connections {
        target: root.editor
        function onTextChanged() {
            if (root.applying || (!root.length && root.quote < 0))
                return;
            const text = root.editor.text;
            const marker = Signatures.track(root.previous, text, root.start, root.length, root.quote);
            if (marker) {
                root.start = marker.start;
                root.quote = marker.quote;
            } else {
                // Once the user edits or deletes the block, changing From must
                // never rewrite it or silently append a second signature.
                root.length = 0;
                root.quote = -1;
                root.automatic = false;
            }
            root.previous = text;
        }
    }
}
