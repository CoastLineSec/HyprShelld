.pragma library

// A detached process still belongs to bard.service. Give the window its own
// lifetime before starting Settings, including when opened from a prompt.
function command(route, anchor, powerWidget) {
    const args = ["/usr/bin/systemd-run", "--user", "--scope", "--quiet", "--collect",
                  "--slice=app.slice", "--description=HyprShelld Settings",
                  "--expand-environment=no", "--", "hyprshelld-settings", "--route", route];
    if (anchor)
        args.push("--anchor", anchor);
    if (powerWidget)
        args.push("--power-widget", powerWidget);
    return args;
}
