pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window
import QtTest
import HyprShelld.UI

TestCase {
    id: testCase
    name: "PowerWidget"
    when: windowShown

    Component {
        id: fixture
        Window {
            id: window
            width: 312
            height: 360
            visible: true
            property alias panel: panel
            property alias controls: actions
            property int dismissals: 0
            property int settingsRequests: 0
            QtObject {
                id: actions
                property bool busy: false
                property bool hibernateSupported: false
                property string errorText: ""
                property var unavailableReasons: ({ lock: "", suspend: "", hibernate: "", logout: "", reboot: "", poweroff: "" })
                property string requested: ""
                signal finished(string action, bool accepted)
                function request(id) { requested = id; }
            }
            PowerPanel {
                id: panel
                anchors.fill: parent
                actions: actions
                onDismissRequested: window.dismissals++
                onSettingsRequested: window.settingsRequests++
            }
        }
    }

    function test_heightFollowsActionsAndScrollsWhenSpaceIsLimited() {
        const w = createTemporaryObject(fixture, testCase)
        const panel = w.panel
        const scroll = findChild(panel, "powerViewport")
        tryVerify(() => panel.implicitHeight > 100)
        const allActionsHeight = panel.implicitHeight
        panel.displaySettings = Object.assign({}, PowerWidgetSettings.defaults, {showLock: false, showSuspend: false})
        tryVerify(() => panel.implicitHeight < allActionsHeight)
        const reducedHeight = panel.implicitHeight
        panel.choose("reboot")
        tryVerify(() => panel.implicitHeight < reducedHeight)
        w.height = panel.implicitHeight
        tryVerify(() => scroll.contentHeight <= scroll.availableHeight + 1)
        w.controls.unavailableReasons = { reboot: "A backup is still running. ".repeat(40) }
        tryVerify(() => scroll.contentHeight > scroll.availableHeight)
    }

    function test_defaultConfirmationAndCancellation() {
        const w = createTemporaryObject(fixture, testCase)
        const restart = findChild(w.panel, "powerAction-reboot")
        const cancel = findChild(w.panel, "powerCancel")
        const confirm = findChild(w.panel, "powerConfirm")
        verify(restart.visible && restart.enabled)
        restart.click()
        verify(w.panel.confirming)
        compare(w.controls.requested, "")
        tryCompare(cancel, "activeFocus", true)
        keyClick(Qt.Key_Space)
        verify(!w.panel.confirming)
        compare(w.controls.requested, "")
        restart.click()
        w.controls.unavailableReasons = { reboot: "A backup is running." }
        tryCompare(confirm, "enabled", false)
        w.panel.choose("reboot")
        compare(w.controls.requested, "")
        w.controls.unavailableReasons = { reboot: "" }
        confirm.click()
        compare(w.controls.requested, "reboot")
        w.controls.errorText = "Access denied."
        w.controls.finished("reboot", false)
        compare(w.dismissals, 0)
        const message = findChild(w.panel, "powerActionMessage")
        tryCompare(message, "text", "Access denied.")
        w.controls.hibernateSupported = true
        w.controls.unavailableReasons = { hibernate: "" }
        w.panel.choose("hibernate")
        tryCompare(message, "visible", false)
        w.controls.unavailableReasons = { hibernate: "Sleep is blocked." }
        tryCompare(message, "text", "Sleep is blocked.")
        findChild(w.panel, "powerCancel").click()
        verify(!w.panel.confirming)
        verify(findChild(w.panel, "powerAction-reboot").visible)
    }

    function test_visibilityLockAndDirectActions() {
        const w = createTemporaryObject(fixture, testCase)
        w.panel.displaySettings = Object.assign({}, PowerWidgetSettings.defaults, {showPowerOff: false, confirmActions: false})
        verify(!findChild(w.panel, "powerAction-poweroff").visible)
        w.panel.choose("poweroff")
        compare(w.controls.requested, "")
        w.panel.choose("lock")
        compare(w.controls.requested, "lock")
        w.panel.choose("suspend")
        compare(w.controls.requested, "suspend")
        verify(!w.panel.confirming)
        w.controls.finished("suspend", true)
        compare(w.dismissals, 1)
        w.panel.settingsRequested()
        compare(w.settingsRequests, 1)
    }

    function test_hibernateTracksSupportAndRequiresFreshConfirmation() {
        const w = createTemporaryObject(fixture, testCase)
        const panel = w.panel
        function hibernate() { return findChild(panel, "powerAction-hibernate") }
        verify(!hibernate().visible)
        panel.choose("hibernate")
        compare(w.controls.requested, "")
        w.controls.hibernateSupported = true
        tryVerify(() => hibernate().visible && hibernate().enabled)
        hibernate().click()
        verify(panel.confirming)
        w.controls.hibernateSupported = false
        tryVerify(() => !panel.confirming)
        compare(panel.pending, "")
        w.controls.hibernateSupported = true
        w.controls.unavailableReasons = {hibernate: "Sleep is inhibited."}
        tryVerify(() => hibernate().visible && !hibernate().enabled)
        w.controls.unavailableReasons = {hibernate: ""}
        panel.choose("hibernate")
        compare(w.controls.requested, "")
        findChild(panel, "powerConfirm").click()
        compare(w.controls.requested, "hibernate")
        w.controls.finished("hibernate", true)
        panel.displaySettings = Object.assign({}, PowerWidgetSettings.defaults, {showHibernate: false})
        tryVerify(() => !hibernate().visible)
    }

    function test_dismissalAndLockDiscardConfirmation() {
        const w = createTemporaryObject(fixture, testCase)
        w.panel.choose("logout")
        verify(w.panel.confirming)
        w.panel.enabled = false
        compare(w.panel.pending, "")
        w.panel.choose("logout")
        compare(w.controls.requested, "")
        w.panel.enabled = true
        w.panel.choose("lock")
        compare(w.controls.requested, "lock")
        verify(!w.panel.confirming)
    }
}
