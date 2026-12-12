pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Window
import QtTest
import HyprShelld.UI as UI
import "../../src/settings" as Settings

TestCase {
    id: test
    name: "NetworkSharing"
    when: windowShown
    Component {
        id: fixture
        Window {
            id: window
            width: 680
            height: 860
            visible: true
            property alias page: page
            property alias quick: quick
            property alias client: client
            property string requested: ""
            QtObject {
                id: client
                property var snapshot: ({
                    nm: true, native: false, adapters: [{name:"wlan0",provider:"nm",index:3}],
                    uplinks: ["wlan0","eth0"], hotspots: [],
                    tunnels: [{id:"nm:test",provider:"NetworkManager",name:"Private VPN",active:false}]
                })
                property bool busy: false
                property string error: ""
                property var calls: []
                function startHotspot(adapter, uplink, ssid, secret) { calls = [...calls,[adapter.name, uplink, ssid, secret.length]] }
                function stopHotspot(id) { calls = [...calls,[id,"stop"]] }
                function tunnelAction(id, verb) { calls = [...calls,[id,verb]] }
            }
            Settings.NetworkSharingPage { id: page; anchors.fill: parent; sharingClient: client; visible: !quick.visible }
            UI.NetworkSharingQuick { id: quick; anchors.top: parent.top; visible: false; sharingClient: client; onSettingsRequested: section => window.requested = section }
        }
    }
    function activate(control) {
        verify(control && control.visible && control.enabled)
        control.forceActiveFocus()
        tryCompare(control, "activeFocus", true)
        keyClick(Qt.Key_Space)
    }
    function test_hotspotReviewAndHandoff() {
        const w = createTemporaryObject(fixture, null)
        verify(w)
        verify(waitForRendering(w.page))
        compare(w.page.uplinks, ["eth0"])
        const button = findChild(w.page, "sharingStart")
        verify(!button.enabled)
        findChild(w.page,"sharingSsid").text = "My hotspot"
        const password = findChild(w.page,"sharingPassword")
        password.text = "example123"
        verify(button.enabled)
        activate(button)
        compare(w.client.calls, [])
        compare(w.page.reviewingStart, true)
        activate(button)
        compare(w.client.calls, [["wlan0","eth0","My hotspot",10]])
        compare(password.text, "")
    }
    function test_tunnelAndWidget() {
        const w = createTemporaryObject(fixture, null)
        verify(w)
        verify(waitForRendering(w.page))
        w.page.section = "vpn"
        activate(findChild(w.page,"tunnelToggle_nm:test"))
        const remove = findChild(w.page,"tunnelRemove_nm:test")
        activate(remove)
        compare(w.client.calls, [["nm:test","up"]])
        activate(remove)
        w.quick.visible = true
        w.client.snapshot = {hotspots:[{id:"ap",name:"Hotspot",owned:false}],tunnels:[{id:"vpn",name:"Office",active:true}]}
        tryVerify(() => !!findChild(w.quick,"quickStop_ap"))
        verify(!findChild(w.quick,"quickStop_ap").enabled)
        activate(findChild(w.quick,"quickTunnel_vpn"))
        activate(findChild(w.quick,"quickVpnSettings"))
        compare(w.requested,"vpn")
        compare(w.client.calls,[["nm:test","up"],["nm:test","forget"],["vpn","down"]])
    }
}
