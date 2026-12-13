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
        id: buttonFixture
        PowerButton {}
    }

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
                powerProfiles: PowerProfilesFixture {}
                backlight: BacklightFixture {}
                onDismissRequested: window.dismissals++
                onSettingsRequested: window.settingsRequests++
            }
        }
    }

    function test_brightnessTracksConfirmedLevelsAndRespectsConfirmation() {
        const w = createTemporaryObject(fixture, testCase)
        const panel = w.panel
        const provider = panel.backlight
        const slider = findChild(panel, "displayBrightnessSlider")
        const label = findChild(panel, "displayBrightnessPercent")
        verify(!slider.visible)
        compare(panel.brightnessHeight, 0)
        provider.available = true
        tryVerify(() => slider.visible && panel.brightnessHeight > 0)
        compare(slider.Accessible.name, "Display brightness")
        compare(slider.value, 40)
        provider.percent = 50
        compare(label.text, "50%")
        compare(slider.value, 50)
        compare(Array.from(provider.requests), [])

        w.requestActivate()
        tryCompare(w, "active", true)
        slider.forceActiveFocus(Qt.TabFocusReason)
        provider.stepPercent = 10
        keyClick(Qt.Key_Right)
        compare(Array.from(provider.requests), [60])
        compare(slider.value, 50)
        provider.errorText = "Permission denied"
        compare(findChild(panel, "displayBrightnessError").text, provider.errorText)
        provider.busy = true
        verify(!slider.enabled)
        provider.percent = 60
        compare(slider.value, 60)
        provider.busy = false
        verify(slider.activeFocus)
        panel.choose("suspend")
        verify(panel.confirming && !slider.visible)
        compare(panel.brightnessHeight, 0)
        findChild(panel, "powerCancel").click()
        verify(slider.visible)
        provider.available = false
        verify(!slider.visible)
        compare(Array.from(provider.requests), [60])
        compare(w.dismissals, 0)
    }

    function test_brightnessDragTargetsOriginalDeviceOnceOnRelease() {
        const w = createTemporaryObject(fixture, testCase)
        const provider = w.panel.backlight
        provider.available = true
        const slider = findChild(w.panel, "displayBrightnessSlider")
        w.requestActivate()
        tryCompare(w, "active", true)
        verify(waitForRendering(slider))
        tryVerify(() => slider.width > 80)
        const y = slider.height / 2
        const x = slider.width * 0.8
        mousePress(slider, slider.width / 2, y)
        verify(slider.pressed)
        mouseMove(slider, x, y)
        compare(Array.from(provider.requests), [])
        provider.deviceRevision++
        provider.percent = 20
        mouseRelease(slider, x, y)
        compare(Array.from(provider.requests), [])
        compare(slider.value, 20)

        mousePress(slider, slider.width / 2, y)
        mouseMove(slider, x, y)
        compare(provider.requests.length, 0)
        mouseRelease(slider, x, y)
        compare(provider.requests.length, 1)
        verify(provider.requests[0] > 70)
        compare(slider.value, 20)
        provider.percent = provider.requests[0]
        compare(slider.value, provider.requests[0])
    }

    function test_profilesFollowProviderAndStaySeparateFromSleepConfirmation() {
        const w = createTemporaryObject(fixture, testCase)
        const provider = w.panel.powerProfiles
        const selector = findChild(w.panel, "powerProfileSelector")
        verify(!selector.visible)
        compare(w.panel.profileSelectorHeight, 0)
        verify(findChild(w.panel, "powerAction-suspend").enabled)
        provider.profiles = ["power-saver", "balanced"]
        provider.activeProfile = "balanced"
        provider.available = true
        tryVerify(() => selector.visible && w.panel.profileSelectorHeight > 0)
        verify(!findChild(selector, "powerProfile_performance"))
        const saver = findChild(selector, "powerProfile_power-saver")
        const balanced = findChild(selector, "powerProfile_balanced")
        verify(balanced.checked && !saver.checked)
        w.requestActivate()
        tryCompare(w, "active", true)
        saver.forceActiveFocus(Qt.TabFocusReason)
        tryCompare(saver, "activeFocus", true)
        keyClick(Qt.Key_Space)
        compare(Array.from(provider.requests), ["power-saver"])
        verify(balanced.checked && !saver.checked)
        compare(w.dismissals, 0)
        provider.activeProfile = "power-saver"
        tryVerify(() => saver.checked && !balanced.checked)
        provider.busy = true
        verify(!balanced.enabled)
        compare(findChild(selector, "powerProfileStatus").text, "Changing power profile…")
        w.panel.choose("suspend")
        verify(w.panel.confirming && !selector.visible)
        provider.available = false
        provider.busy = false
        provider.available = true
        verify(w.panel.confirming && !selector.visible)
        findChild(w.panel, "powerCancel").click()
        tryVerify(() => !w.panel.confirming && selector.visible)
        compare(w.controls.requested, "")
    }

    function test_powerSupplyReadout_data() {
        return [
            { tag: "discharging", kind: "battery", percentage: 67.6, state: "discharging", seconds: 7500,
              level: "68%", detail: "Discharging · 2 h 5 min remaining" },
            { tag: "charging", kind: "battery", percentage: 41, state: "charging", seconds: 2100,
              level: "41%", detail: "Charging · 35 min until full" },
            { tag: "short-estimate", kind: "ups", percentage: 1, state: "discharging", seconds: 10,
              level: "1%", detail: "Discharging · less than a minute remaining" },
            { tag: "no-estimate", kind: "battery", percentage: 2, state: "charging", seconds: 0,
              level: "2%", detail: "Charging" },
            { tag: "full-at-charge-limit", kind: "battery", percentage: 80, state: "fully-charged", seconds: 3600,
              level: "80%", detail: "Fully charged" },
            { tag: "empty", kind: "battery", percentage: 0, state: "empty", seconds: 0,
              level: "0%", detail: "Empty" },
            { tag: "waiting", kind: "battery", percentage: 56, state: "pending-charge", seconds: 3600,
              level: "56%", detail: "Waiting to charge" },
            { tag: "unknown", kind: "battery", percentage: -1, state: "unknown", seconds: 3600,
              level: "", detail: "Status unavailable" }
        ]
    }

    function test_powerSupplyReadout(data) {
        const w = createTemporaryObject(fixture, testCase)
        const face = createTemporaryObject(buttonFixture, w.contentItem, {edge: "left"})
        const summary = findChild(w.panel, "powerBatterySummary")
        const level = findChild(summary, "powerBatteryPercentage")
        const detail = findChild(summary, "powerBatteryState")
        const icon = findChild(face, "powerBatteryIcon")
        const sessionIcon = findChild(face, "powerSessionIcon")
        verify(!summary.visible && !icon.visible && sessionIcon.visible)
        tryVerify(() => w.panel.implicitHeight > 100)
        const withoutSummary = w.panel.implicitHeight
        w.panel.battery = {kind: data.kind, percentage: data.percentage, state: data.state, secondsRemaining: data.seconds}
        face.battery = w.panel.battery
        verify(summary.visible && icon.visible && !sessionIcon.visible)
        compare(level.text, data.level)
        compare(level.visible, data.level !== "")
        compare(detail.text, data.detail)
        compare(face.Accessible.name, "Power")
        compare(face.Accessible.description, summary.Accessible.name)
        verify(summary.Accessible.name.startsWith(data.kind === "ups" ? "UPS" : "Battery"))
        verify(summary.Accessible.name.endsWith(data.detail))
        verify(icon.width <= face.implicitWidth && icon.height <= face.implicitHeight)
        tryVerify(() => w.panel.batterySummaryHeight > 0
            && w.panel.implicitHeight >= withoutSummary + w.panel.batterySummaryHeight - 1)
        w.panel.choose("suspend")
        verify(!summary.visible && w.panel.confirming)
        findChild(w.panel, "powerCancel").click()
        verify(summary.visible && !w.panel.confirming)
        w.panel.battery = null
        face.battery = null
        tryCompare(w.panel, "batterySummaryHeight", 0)
        tryCompare(w.panel, "implicitHeight", withoutSummary)
        verify(!summary.visible && !icon.visible && sessionIcon.visible)
        compare(face.Accessible.description, "Open session and power actions")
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
        w.requestActivate()
        tryCompare(w, "active", true)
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
