.pragma library

// A draft can end in the middle of a quoted name or an angle address.
// Keep that text together until the user closes it or edits it again.
function segments(text) {
    const tokens = [];
    let start = 0;
    let quoted = false;
    let angle = false;
    for (let i = 0; i < text.length; ++i) {
        const ch = text[i];
        if (quoted && ch === "\\") {
            ++i;
        } else if (ch === '"') {
            quoted = !quoted;
        } else if (!quoted) {
            if (ch === "<") {
                angle = true;
            } else if (ch === ">") {
                angle = false;
            } else if (!angle && /[,;\r\n\t\u2028\u2029]/.test(ch)) {
                const token = singleLine(text.slice(start, i)).trim();
                if (token)
                    tokens.push(token);
                start = i + 1;
            }
        }
    }
    return {tokens, tail: singleLine(text.slice(start))};
}

function singleLine(text) {
    return text.replace(/\r\n|[\r\n\t\u2028\u2029]/g, " ");
}

function split(text) {
    const {tokens, tail} = segments(text);
    if (tail.trim())
        tokens.push(tail.trim());
    return tokens;
}

// Advisory checks for the common mailbox forms used in the composer.
// Preserve the original spelling even when the format is unrecognized.
function mailboxValid(address) {
    const at = address.lastIndexOf("@");
    if (at < 1 || at > 64 || address.length > 254)
        return false;
    const local = address.slice(0, at);
    const domain = address.slice(at + 1);
    if (!/^"(?:[^"\\]|\\.)+"$/.test(local)) {
        if (local.startsWith(".") || local.endsWith(".") || local.includes("..")
                || /[\s()<>,;:\\"@\[\]]/.test(local))
            return false;
    }
    const labels = domain.split(".");
    return labels.length > 1 && !/\s/.test(domain) && !/^\d+$/.test(labels[labels.length - 1])
        && labels.every(part => part.length <= 63 && !part.startsWith("-") && !part.endsWith("-")
            && /^[a-zA-Z0-9\u00a1-\ud7ff\uf900-\ufffd-]+$/.test(part));
}

function parse(text) {
    const raw = text.trim();
    let address = raw;
    let name = "";
    let valid = !/[\x00-\x1f\x7f-\x9f\u200b-\u200f\u2028-\u202e\u2066-\u2069\ufeff]/.test(raw);
    if (raw.endsWith(">")) {
        const start = raw.lastIndexOf("<");
        valid = valid && start >= 0;
        name = raw.slice(0, start).trim();
        address = raw.slice(start + 1, -1).trim();
        if (/^"(?:[^"\\]|\\.)*"$/.test(name))
            name = name.slice(1, -1).replace(/\\(.)/g, "$1").trim();
        else if (/[",;<>@:\\]/.test(name))
            valid = false;
    }
    valid = valid && mailboxValid(address);
    const label = valid ? (name && !name.includes("@") ? name : address) : raw;
    const key = valid ? address.toLowerCase().normalize() : "";
    return {raw, label, address, key, valid};
}
