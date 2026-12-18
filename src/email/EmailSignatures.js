.pragma library

function validText(text) {
    return typeof text === "string" && text.length <= 4096 && (!text || !!text.trim())
        && !/[\u0000-\u0008\u000b-\u001f\u007f-\u009f\u2028\u2029]/.test(text)
        // QML's regexp engine can match half of a valid surrogate pair.
        && !/[\ud800-\udfff]/.test(text.replace(/[\ud800-\udbff][\udc00-\udfff]/g, ""));
}

function format(text) {
    return text ? "\n\n-- \n" + text : "";
}

// A quote anchor is measured in the body without its signature. On ordinary
// edits, keep the marker only when the complete original block is untouched.
function track(previous, current, start, length, quote) {
    const delta = current.length - previous.length;
    const end = start + length;
    if (length) {
        if (start + delta >= 0 && current.endsWith(previous.slice(start))) {
            if (quote >= 0 && (quote === start || current.endsWith(previous.slice(quote))))
                quote += delta;
            start += delta;
        } else if (quote !== start || !current.startsWith(previous.slice(0, end))
                   || current.charAt(end) !== "\n") {
            // Suffix edits are safe only inside the quoted history.
            return null;
        }
    } else if (quote >= 0 && current.endsWith(previous.slice(quote))) {
        quote += delta;
    }
    if (quote >= 0) {
        const position = quote < start ? quote : quote + length;
        if (current.slice(position, position + 2) !== "\n\n")
            quote = -1;
    }
    return {start, length, quote};
}
