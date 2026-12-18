.pragma library

function suggestsFile(text) {
    if (!/\b(?:attach(?:ed|ing|ments?)|enclosed)\b/i.test(text))
        return false;
    const line = text.toLowerCase().replace(/\b(?:https?:\/\/|www\.|mailto:)\S+|(?:^|\s)\S*@\S+/g, " … ")
        .replace(/\s+/g, " ");
    const keywords = /\b(?:attached|attaching|attachments?|enclosed)\b/g;
    let match;
    while ((match = keywords.exec(line))) {
        // Keep context local to this clause. An earlier denial must not hide
        // a later promise to include another file.
        const before = line.slice(Math.max(0, match.index - 64), match.index).split(/[.!?;,]/).pop().trim();
        const after = line.slice(keywords.lastIndex, keywords.lastIndex + 48).trim();
        if (/\b(?:no|not|nothing|never|without|forgot|unable)\b|n['’]t\b/.test(before)
                || /^(?:nothing|no|none)\b/.test(after))
            continue;
        if (/^(?:in|from|to) (?:my|our|your|the) (?:last|previous|earlier|original) (?:e-?mail|message)\b/.test(after))
            continue;
        if (/^to\b/.test(after) && !/^to (?:this|the) (?:e-?mail|message)\b/.test(after))
            continue;

        if (/\b(?:see|find|check|open|review|read|view|download|refer to|look at)(?: the| my| our)?$/.test(before))
            return true;
        if (match[0].startsWith("attachment")) {
            if (/\b(?:as an?|in the|(?:here(?:['’]s| is| are)|included) (?:the|an?|my|our))$/.test(before)
                    || (!before && after.startsWith(":")))
                return true;
        } else if (match[0] === "attaching") {
            if (!before || /\b(?:i['’]m|we['’]re|i am|we are)(?: also)?$/.test(before))
                return true;
        } else if (/\b(?:i|we)(?:['’]ve| have)?(?: also| just)?$/.test(before)
                   || /\b(?:is|are|(?:has|have) been|files?|documents?|pdfs?|reports?|photos?|images?|invoices?|résumé|resume|proposals?)$/.test(before)
                   || ((!before || before === "the") && /^(?:$|[.:]|(?:is|are|please|you|files?|documents?|reports?|photos?|pdfs?|invoices?)\b)/.test(after))) {
            return true;
        }
    }
    return false;
}

function mentioned(subject, plainBody, signatureRange) {
    if (subject && !/^\s*(?:re|fwd?)\s*:/i.test(subject) && suggestsFile(subject))
        return true;
    if (!plainBody || !/attach|enclos/i.test(plainBody))
        return false;

    // Remove just the tracked block. Signatures can precede quoted history,
    // which can itself contain new, unquoted inline answers.
    let body = plainBody;
    if (signatureRange) {
        const {start, length} = signatureRange;
        const separator = "\n\n-- \n";
        if (Number.isInteger(start) && start >= 0 && Number.isInteger(length) && length > separator.length
                && start + length <= body.length && body.startsWith(separator, start))
            body = body.slice(0, start) + body.slice(start + length);
    }

    // Iterate nonempty lines without allocating an array for a large draft.
    const lines = /[^\r\n\u2028\u2029]+/g;
    let byline = false;
    let row;
    while ((row = lines.exec(body))) {
        const line = row[0].trim();
        if (!line)
            continue;
        if (line.startsWith(">")) {
            byline = false;
            continue;
        }
        if (byline || line === "--" || /^-{2,}\s*(?:forwarded|original) message\s*-{2,}$/i.test(line)
                || /^(?:begin )?forwarded message:$/i.test(line)
                || (/^from:/i.test(line) && /^\s*(?:sent|date):/i.test(body.slice(lines.lastIndex, lines.lastIndex + 32))))
            break;
        byline = /\bwrote:$/i.test(line) || /^original message:?$/i.test(line);
        if (!byline && suggestsFile(line))
            return true;
    }
    return false;
}
