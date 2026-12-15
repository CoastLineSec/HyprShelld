.pragma library

// Hyprland 0.56 can send a bare none for an unmapped layout. Accept only
// that field, including on auxiliary keyboards in the same device snapshot.
function devices(payload) {
    if (!payload.trim().endsWith("}"))
        return null;
    try {
        return JSON.parse(payload.replace(/"active_layout_index"\s*:\s*none(?=\s*[,}])/g,
            '"active_layout_index":null'));
    } catch (error) {
        return null;
    }
}

function completeResponse(command, payload) {
    return command === "j/devices" ? devices(payload) !== null : payload.trim() === "ok";
}

function clean(value) {
    return typeof value === "string" ? value.slice(0, 160)
        .replace(/[\x00-\x1f\x7f\u2028-\u202e\u2066-\u2069]/g, " ").trim() : "";
}

// One shared read serves all visible widgets. Keep the compositor address
// private to this observation so a replacement during a switch is detected.
function snapshots(payload, selectors, groupNames) {
    const rows = devices(payload)?.keyboards;
    if (!Array.isArray(rows))
        return null;
    const result = [];
    for (const selector of selectors) {
        const matches = rows.filter(row => selector === "" ? row?.main === true : row?.name === selector);
        if (matches.length !== 1)
            continue;
        const device = matches[0];
        result.push({
            selector,
            identity: [device.name, device.address],
            keyboard: describe(device, groupNames)
        });
    }
    return result;
}

function describe(device, groupNames) {
    const name = clean(device.active_keymap);
    const index = device.active_layout_index;
    const codes = typeof device.layout === "string" ? device.layout.split(",") : [];
    const variants = typeof device.variant === "string" ? device.variant.split(",") : [];
    // Custom keymaps may have an active name without an enumerable group list.
    let mapped = Number.isInteger(index) && index >= 0 && index < codes.length
        && codes.length <= 4 && codes.every(code => clean(code).length > 0);
    // With a custom keymap Hyprland can still report the saved layout list.
    // Compare the active name to the compiled group, not the registry label.
    if (mapped && name && groupNames) {
        const expected = groupNames(device)[index];
        if (expected && clean(expected) !== name)
            mapped = false;
    }
    const layouts = mapped ? codes.map((value, i) => {
        const code = clean(value).toUpperCase();
        const variant = clean(variants[i]);
        return { code, variant, label: variant ? code + " · " + variant : code };
    }) : [];
    const active = layouts[index];
    return {
        available: true, device: clean(device.name), layouts, index: mapped ? index : -1,
        code: active?.code ?? "", name: name || active?.label || "",
        capsLock: typeof device.capsLock === "boolean" ? device.capsLock : null,
        numLock: typeof device.numLock === "boolean" ? device.numLock : null
    };
}

function sameKeymap(previous, current) {
    return !!previous && !!current && previous.selector === current.selector
        && JSON.stringify(previous.identity) === JSON.stringify(current.identity)
        && JSON.stringify(previous.keyboard.layouts) === JSON.stringify(current.keyboard.layouts);
}

// Named targets must be exact observed names accepted by the native selector
// validator. In particular "all", "current" and "active" are commands, too.
function switchRequest(previous, current, target, validKeyboard) {
    if (!sameKeymap(previous, current) || !Number.isInteger(target) || target < 0
            || target >= current.keyboard.layouts.length || current.keyboard.index < 0
            || previous.keyboard.index !== current.keyboard.index || target === current.keyboard.index)
        return "";
    const selector = current.selector;
    if (selector !== "" && (!validKeyboard || !validKeyboard(selector) || selector !== current.identity[0]))
        return "";
    return "/switchxkblayout " + (selector || "main") + " " + target;
}
