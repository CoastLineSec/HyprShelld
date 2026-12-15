.pragma library

const prefix = "hyprland.input.kb_";

function snapshot(values) {
    const result = {};
    for (const key of ["layout", "variant", "options", "model", "rules", "file"]) {
        const value = values?.[prefix + key];
        if (typeof value !== "string")
            return null;
        result[key] = value;
    }
    return result;
}

function readRows(saved, catalog) {
    const codes = saved.layout.split(",");
    const variants = saved.variant.split(",");
    if (codes.length > 4 || variants.length > codes.length)
        return [];
    const rows = [];
    for (let i = 0; i < codes.length; ++i) {
        const item = catalog.find(row => row.code === codes[i] && row.variant === (variants[i] || ""));
        if (!item)
            return [];
        rows.push(item);
    }
    return rows;
}

function groupOptions(options) {
    return options.split(",").filter(item => item.trim().startsWith("grp:")).map(item => item.trim());
}

// Leave every unrelated option in its original position. An existing combination
// of group shortcuts is replaced only when the user selects a different one.
function withShortcut(options, shortcut) {
    const before = groupOptions(options);
    if (before.join(",") === shortcut)
        return options;
    const result = [];
    let inserted = false;
    for (const item of options ? options.split(",") : []) {
        if (!item.trim().startsWith("grp:")) {
            result.push(item);
        } else if (!inserted && shortcut) {
            result.push(shortcut);
            inserted = true;
        }
    }
    if (shortcut && !inserted)
        result.push(shortcut);
    return result.join(",");
}

function patch(saved, rows, shortcut) {
    if (!saved || saved.file || !rows.length || rows.length > 4)
        return {};
    const changes = {};
    const layouts = rows.map(row => row.code).join(",");
    if (saved.layout !== layouts)
        changes[prefix + "layout"] = layouts;
    // The nth field belongs to the nth layout, including empty fields.
    const variants = rows.map(row => row.variant);
    const variant = variants.some(Boolean) ? variants.join(",") : "";
    if (saved.variant.replace(/,+$/, "") !== variant.replace(/,+$/, "")
            || saved.variant.split(",").length > rows.length)
        changes[prefix + "variant"] = variant;
    const options = withShortcut(saved.options, shortcut);
    if (saved.options !== options)
        changes[prefix + "options"] = options;
    return changes;
}

function normalize(text) {
    return text.toLowerCase().normalize("NFD").replace(/[\u0300-\u036f]/g, "");
}

function matches(catalog, query, chosen) {
    const words = normalize(query).trim().split(/\s+/);
    const exact = [];
    const direct = [];
    const rest = [];
    for (const item of catalog) {
        if (chosen.some(row => row.code === item.code && row.variant === item.variant))
            continue;
        if ((words.length === 1 && words[0] === item.code && !item.variant)
                || (words.length === 2 && words.includes(item.code) && words.includes(item.variant))
                || (query.trim() && normalize(item.name).replace(/[(),]/g, "") === words.join(" "))) {
            exact.push(item);
            continue;
        }
        const title = normalize([item.code, item.variant, item.name].join(" "));
        if (words.every(word => title.includes(word)))
            direct.push(item);
        else if (words.every(word => title.includes(word) || normalize(item.language).includes(word)))
            rest.push(item);
    }
    return exact.concat(direct, rest);
}
