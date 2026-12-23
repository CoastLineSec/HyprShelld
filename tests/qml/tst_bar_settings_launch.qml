import QtQuick
import QtTest
import "../../src/bard/SettingsLaunch.js" as SettingsLaunch

TestCase {
    name: "BarSettingsLaunch"

    function test_scopedRoute_data() {
        return [
            { tag: "bar", route: "settings.bar", extra: [] },
            { tag: "lock privacy", route: "settings.lock-login.notification-privacy",
              anchor: "notification-privacy", extra: ["--anchor", "notification-privacy"] },
            { tag: "network", route: "settings.network", anchor: "", extra: [] },
            { tag: "review", route: "settings.network.firewall", anchor: "firewall",
              extra: ["--anchor", "firewall"] },
            { tag: "night light", route: "settings.appearance.night-light", anchor: "night-light",
              extra: ["--anchor", "night-light"] },
            { tag: "instance", route: "settings.power", widget: "power-2",
              extra: ["--power-widget", "power-2"] }
        ];
    }

    function test_scopedRoute(data) {
        const args = SettingsLaunch.command(data.route, data.anchor, data.widget);
        compare(args[0], "/usr/bin/systemd-run");
        const separator = args.indexOf("--");
        const options = args.slice(1, separator);
        for (const option of ["--user", "--scope", "--collect", "--slice=app.slice", "--expand-environment=no"])
            verify(options.includes(option), option);
        compare(args.slice(separator + 1), ["hyprshelld-settings", "--route", data.route].concat(data.extra));
    }
}
