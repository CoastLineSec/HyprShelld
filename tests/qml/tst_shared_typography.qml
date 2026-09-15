pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Window
import QtTest
import HyprShelld.UI

TestCase {
    id: testCase
    name: "SharedTypographyPropagation"
    when: windowShown
    property var previousProvider: null

    QtObject {
        id: preferences
        property bool available: true
        property bool sharedTypographySupported: true
        property string fontFamily: ""
        property string iconTheme: ""
        property string appearanceMode: "dark"
        property bool effectiveAppearanceSupported: true
        property string effectiveAppearanceMode: "dark"
        property string appearanceAutomationSource: "desktop"
        property string scheduledAppearanceMode: "dark"
    }
    Component {
        id: harness
        // A plain QQuickWindow matches a shell surface: no ApplicationWindow
        // font binding may conceal missing propagation into actual Text items.
        Window {
            width: 640
            height: 360
            visible: true
            Text {
                objectName: "plainText"
                x: 20; y: 20
                text: "WWWW iiiii MMMM 11"
                font.pixelSize: 18
                font.weight: Font.DemiBold
                font.family: ShellTheme.fontFamily
            }
            Label {
                objectName: "plainLabel"
                x: 20; y: 60
                text: "WWWW iiiii MMMM 11"
                font.pixelSize: 18
                font.weight: Font.DemiBold
                font.family: ShellTheme.fontFamily
            }
            TimeWidget {
                x: 20; y: 100
                width: implicitWidth
                height: 40
                clockRunning: false
                currentTime: new Date(2026, 8, 14, 9, 41, 7)
                animationsEnabled: false
            }
            LauncherApplicationTile {
                objectName: "launcherTile"
                x: 20; y: 160
                width: 160; height: 150
                desktopId: "org.example.Typography.desktop"
                name: "Typography fixture"
                genericName: "Typeface check"
                comment: ""
                iconSource: ""
                hasActions: false
                animationsEnabled: false
            }
        }
    }
    Component {
        id: applicationHarness
        ApplicationWindow {
            width: 640; height: 300; visible: true
            font.family: ShellTheme.fontFamily
            Label {
                objectName: "inheritedLabel"
                x: 20; y: 20
                text: "Settings label"
                font.pixelSize: 18
            }
            Button {
                objectName: "inheritedButton"
                x: 20; y: 70
                text: "Settings action"
                font.pixelSize: 16
            }
            TextField {
                objectName: "inheritedTextField"
                x: 20; y: 120
                text: "Settings input"
                font.pixelSize: 16
            }
            TimeWidget {
                x: 20; y: 180
                width: implicitWidth; height: 40
                clockRunning: false
                currentTime: new Date(2026, 8, 14, 9, 41, 7)
                animationsEnabled: false
            }
        }
    }

    function init() {
        previousProvider = ShellTheme.appearanceProvider;
        preferences.available = true;
        preferences.sharedTypographySupported = true;
        preferences.fontFamily = "";
        preferences.iconTheme = "";
        ShellTheme.appearanceProvider = preferences;
    }
    function cleanup() {
        // Restore both the global application font and the singleton provider.
        preferences.fontFamily = "";
        preferences.iconTheme = "";
        ShellTheme.appearanceProvider = previousProvider;
        previousProvider = null;
    }
    function otherFont() {
        const current = ShellTheme.fontFamily;
        for (const choice of ShellTheme.identity.fontChoices)
            if (choice.value && choice.value !== current) return choice.value;
        fail("The test environment needs a second system-wide font family");
        return "";
    }
    function childWithText(item, text) {
        if (item.text !== undefined && item.text === text) return item;
        for (const child of item.children || []) {
            const found = childWithText(child, text);
            if (found) return found;
        }
        return null;
    }
    function label(window, kind) {
        if (kind === "launcher")
            return childWithText(findChild(window, "launcherTile"), "Typography fixture");
        return findChild(window, kind);
    }
    function cases() {
        return ["plainText", "plainLabel", "timeWidgetLabel", "launcher"]
            .map(kind => ({tag: kind, kind}));
    }
    function test_existingTextFollowsSharedFamily_data() { return cases(); }
    function test_existingTextFollowsSharedFamily(data) {
        const window = createTemporaryObject(harness, testCase);
        verify(window !== null);
        const text = label(window, data.kind);
        verify(text !== null);
        const original = ShellTheme.fontFamily;
        const selected = otherFont();
        preferences.fontFamily = selected;
        waitForRendering(text);
        compare(ShellTheme.fontFamily, selected);
        compare(text.font.family, selected);
        preferences.fontFamily = "";
        waitForRendering(text);
        compare(text.font.family, original);
    }
    function test_newTextUsesSavedSharedFamily_data() { return cases(); }
    function test_newTextUsesSavedSharedFamily(data) {
        const selected = otherFont();
        preferences.fontFamily = selected;
        const window = createTemporaryObject(harness, testCase);
        verify(window !== null);
        const text = label(window, data.kind);
        verify(text !== null);
        waitForRendering(text);
        compare(text.font.family, selected);
    }
    function test_applicationWindowControlsInheritLiveFont_data() {
        return ["inheritedLabel", "inheritedButton", "inheritedTextField", "timeWidgetLabel"]
            .map(kind => ({tag: kind, kind}));
    }
    function test_applicationWindowControlsInheritLiveFont(data) {
        const window = createTemporaryObject(applicationHarness, testCase);
        verify(window !== null);
        const control = findChild(window, data.kind);
        verify(control !== null);
        const original = ShellTheme.fontFamily;
        const selected = otherFont();
        preferences.fontFamily = selected;
        waitForRendering(control);
        compare(control.font.family, selected);
        preferences.fontFamily = "";
        waitForRendering(control);
        compare(control.font.family, original);
    }
    function test_serviceOutageRetainsValidatedAppearance() {
        const window = createTemporaryObject(harness, testCase);
        verify(window !== null);
        const text = findChild(window, "timeWidgetLabel");
        const selected = otherFont();
        const iconChoice = Array.from(ShellTheme.identity.iconChoices)
            .find(choice => choice.value !== "");
        verify(iconChoice !== undefined, "The test environment needs a system icon theme");
        preferences.fontFamily = selected;
        preferences.iconTheme = iconChoice.value;
        compare(text.font.family, selected);
        compare(ShellTheme.iconTheme, iconChoice.value);
        preferences.available = false;
        preferences.sharedTypographySupported = false;
        waitForRendering(text);
        compare(ShellTheme.fontFamily, selected);
        compare(text.font.family, selected);
        compare(ShellTheme.iconTheme, iconChoice.value);
        preferences.available = true;
        preferences.sharedTypographySupported = true;
        compare(text.font.family, selected);
    }
    function test_missingOldServiceFieldsUseDesktopDefaults() {
        const baselineFont = ShellTheme.fontFamily;
        const baselineIcons = ShellTheme.iconTheme;
        preferences.fontFamily = otherFont();
        ShellTheme.appearanceProvider = {
            available: true, appearanceMode: "dark", effectiveAppearanceSupported: true,
            effectiveAppearanceMode: "dark", appearanceAutomationSource: "desktop",
            scheduledAppearanceMode: "dark"
        };
        compare(ShellTheme.fontFamily, baselineFont);
        compare(ShellTheme.iconTheme, baselineIcons);
    }
}
