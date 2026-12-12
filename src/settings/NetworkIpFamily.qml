pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ColumnLayout {
    id: root

    required property string family
    readonly property bool v6: family === "ipv6"
    readonly property string label: v6 ? qsTr("IPv6") : qsTr("IPv4")
    readonly property var methods: ["auto", "manual", "disabled"]
    property string method: "auto"
    property bool showRoutes: false
    property bool supportsDomains: false
    readonly property var values: {
        const result = {
            method: method,
            addresses: method === "disabled" ? [] : entries(addresses.text),
            gateway: method === "disabled" ? "" : gateway.text.trim(),
            autoDns: autoDns.checked,
            dns: method === "disabled" ? [] : entries(dns.text),
            routes: method === "disabled" ? [] : routes.text.split("\n").map(value => value.trim()).filter(Boolean)
        };
        if (supportsDomains)
            result.domains = method === "disabled" ? [] : entries(domains.text);
        return result;
    }

    function entries(text: string): var {
        return text.trim().split(/[\s,]+/).filter(Boolean);
    }
    function load(values) {
        supportsDomains = values.domains !== undefined;
        domains.text = (values.domains ?? []).join(", ");
        method = values.method;
        addresses.text = (values.addresses ?? []).join(", ");
        gateway.text = values.gateway ?? "";
        autoDns.checked = !!values.autoDns;
        dns.text = (values.dns ?? []).join(", ");
        routes.text = (values.routes ?? []).join("\n");
        showRoutes = routes.text.length > 0;
    }

    component Caption: Label {
        Layout.fillWidth: true
        color: ShellTheme.onSurface
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
    }
    spacing: 6
    Caption { text: qsTr("Address assignment") }
    ShellComboBox {
        objectName: root.family + "Method"
        Layout.fillWidth: true
        Accessible.name: qsTr("%1 address assignment").arg(root.label)
        model: [qsTr("Automatic"), qsTr("Manual"), qsTr("Disabled")]
        currentIndex: root.methods.indexOf(root.method)
        onActivated: index => root.method = root.methods[index]
    }
    ColumnLayout {
        Layout.fillWidth: true
        visible: root.method !== "disabled"
        spacing: 6
        Caption { text: root.method === "manual" ? qsTr("Addresses with prefix length") : qsTr("Additional addresses (optional)") }
        ShellTextField {
            id: addresses
            objectName: root.family + "Addresses"
            Layout.fillWidth: true
            Accessible.name: qsTr("%1 addresses with prefix length").arg(root.label)
            placeholderText: root.v6 ? "2001:db8::10/64" : "192.0.2.10/24"
            selectByMouse: true
        }
        Caption { text: qsTr("Gateway (optional)") }
        ShellTextField {
            id: gateway
            objectName: root.family + "Gateway"
            Layout.fillWidth: true
            Accessible.name: qsTr("%1 gateway").arg(root.label)
            placeholderText: root.v6 ? "2001:db8::1" : "192.0.2.1"
            selectByMouse: true
        }
        Caption { text: qsTr("DNS servers"); Layout.topMargin: 6 }
        ShellSwitch {
            id: autoDns
            objectName: root.family + "AutoDns"
            visible: root.method === "auto"
            text: qsTr("Use network-provided DNS")
            Accessible.name: qsTr("Use network-provided %1 DNS").arg(root.label)
        }
        ShellTextField {
            id: dns
            objectName: root.family + "Dns"
            Layout.fillWidth: true
            Accessible.name: qsTr("%1 DNS servers").arg(root.label)
            placeholderText: root.v6 ? "2001:db8::53, 2001:db8::54" : "192.0.2.53, 192.0.2.54"
            selectByMouse: true
        }
        Caption { visible: root.supportsDomains; text: qsTr("DNS search and routing domains") }
        ShellTextField {
            id: domains
            objectName: root.family + "Domains"
            Layout.fillWidth: true
            visible: root.supportsDomains
            Accessible.name: qsTr("%1 DNS domains").arg(root.label)
            placeholderText: "example.org, ~internal.example.org"
            selectByMouse: true
        }
        Caption {
            visible: root.supportsDomains
            text: qsTr("Prefix a routing-only domain with ~. Use ~. to route all other DNS queries to this link.")
            color: ShellTheme.onSurfaceMuted
        }
        ShellButton {
            objectName: root.family + "ShowRoutes"
            text: root.showRoutes ? qsTr("Hide routes") : qsTr("Edit routes")
            onClicked: root.showRoutes = !root.showRoutes
        }
        Caption {
            visible: root.showRoutes
            text: qsTr("Enter one destination and prefix per line. Optionally add “via” and a gateway, or “metric” and a number.")
            color: ShellTheme.onSurfaceMuted
        }
        ShellTextArea {
            id: routes
            objectName: root.family + "Routes"
            Layout.fillWidth: true
            visible: root.showRoutes
            Accessible.name: qsTr("%1 routes").arg(root.label)
            placeholderText: root.v6 ? "2001:db8:1::/64 via 2001:db8::1 metric 50" : "198.51.100.0/24 via 192.0.2.1 metric 50"
            wrapMode: TextEdit.WrapAnywhere
            selectByMouse: true
        }
    }
}
