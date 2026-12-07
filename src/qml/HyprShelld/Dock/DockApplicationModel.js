.pragma library

// A window supplies its own app ID. Only a desktop entry may supply a launch target.
function addAlias(index, alias, entry) {
    if (alias)
        index.set(alias, index.has(alias) && index.get(alias) !== entry ? null : entry);
}

function indexEntries(entries) {
    const ids = new Map();
    const classes = new Map();
    const folded = new Map();
    for (const entry of entries) {
        if (!entry || !entry.id || entry.noDisplay)
            continue;
        ids.set(entry.id + ".desktop", entry);
        addAlias(classes, entry.startupClass, entry);
        addAlias(folded, entry.id.toLowerCase(), entry);
        if (entry.startupClass)
            addAlias(folded, entry.startupClass.toLowerCase(), entry);
    }
    return {ids, classes, folded};
}

function matchEntry(appId, catalog) {
    if (!appId)
        return null;
    const exact = catalog.ids.get(appId + ".desktop") || catalog.ids.get(appId);
    if (exact)
        return exact;
    if (catalog.classes.has(appId))
        return catalog.classes.get(appId);
    return catalog.folded.get(appId.toLowerCase()) || null;
}

// An unidentified window may later announce an app ID. Until then it has its own live-only row.
function anonymousKeys() {
    const keys = new WeakMap();
    let next = 0;
    return window => {
        if (!keys.has(window))
            keys.set(window, "window:" + ++next);
        return keys.get(window);
    };
}

function project(windows, catalog, pins, settingsId, settingsLabel, anonymousKey) {
    const groups = new Map();

    function add(key, desktopId, label, iconName, pinned, fixed) {
        const row = {key, desktopId, label, iconName, pinned, fixed, windows: []};
        groups.set(key, row);
        return row;
    }

    add("entry:" + settingsId, settingsId, settingsLabel, "preferences-system", true, true);
    for (const desktopId of pins) {
        const entry = catalog.ids.get(desktopId);
        add("entry:" + desktopId, desktopId, entry?.name || desktopId, entry?.icon || "", true, false);
    }

    // Layer-shell surfaces don't appear in the foreign toplevel list. A transient
    // dialog belongs to the application window rather than being a separate app.
    for (const window of windows) {
        if (!window || window.parent)
            continue;
        const appId = window.appId || "";
        const entry = matchEntry(appId, catalog);
        const desktopId = entry ? entry.id + ".desktop" : "";
        let key;
        if (entry)
            key = "entry:" + desktopId;
        else if (appId && groups.get("entry:" + appId + ".desktop")?.pinned)
            key = "entry:" + appId + ".desktop";
        else if (appId && groups.get("entry:" + appId)?.pinned)
            key = "entry:" + appId;
        else
            key = appId ? "app:" + appId : anonymousKey(window);
        const row = groups.get(key) || add(key, desktopId, entry?.name || appId || window.title || "…",
                                          entry?.icon || "", false, false);
        row.windows.push(window);
    }
    return Array.from(groups.values());
}

function activateNext(windows) {
    if (!windows.length)
        return false;
    const active = windows.findIndex(window => window.activated);
    windows[(active + 1) % windows.length].activate();
    return true;
}
