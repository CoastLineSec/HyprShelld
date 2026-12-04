import QtQuick
import QtQuick.Window
import QtQuick.Controls
import QtTest
import HyprShelld.UI

TestCase {
    id: testCase

    name: "LauncherButton"
    when: windowShown

    SignalSpy {
        id: requestSpy
        signalName: "requested"
    }

    Component {
        id: buttonWindowComponent

        Window {
            width: 180
            height: 100
            visible: true

            property alias launcherButton: launcherButton

            LauncherButton {
                id: launcherButton

                x: 20
                y: 20
                width: 40
                height: 40
                outputName: "DP-4"
                animationsEnabled: false
            }
        }
    }

    function cleanup() {
        requestSpy.target = null;
        requestSpy.clear();
    }

    function test_pointerAndKeyboardActivationAreAccessible() {
        const window = createTemporaryObject(buttonWindowComponent, testCase);
        verify(window !== null);
        const launcherButton = window.launcherButton;
        const control = findChild(launcherButton, "launcherButtonControl");
        const glyph = findChild(launcherButton, "launcherButtonGlyph");
        verify(control !== null);
        verify(glyph !== null);
        compare(control.enabled, true);
        compare(control.Accessible.role, Accessible.Button);
        compare(control.Accessible.name, "Open Launcher");
        verify(control.Accessible.description.indexOf("DP-4") >= 0);
        compare(control.Accessible.ignored, false);
        verify(control.width >= 40);
        verify(control.height >= 40);

        requestSpy.target = launcherButton;
        mouseClick(control);
        compare(requestSpy.count, 1);

        window.requestActivate();
        tryCompare(window, "active", true);
        control.forceActiveFocus();
        tryCompare(control, "activeFocus", true);
        keyClick(Qt.Key_Space);
        compare(requestSpy.count, 2);

        window.destroy();
    }

    function test_stationaryPointerCanActivateButtonWithTooltipOpen() {
        const window = createTemporaryObject(buttonWindowComponent, testCase, { height: 42 });
        verify(window !== null);
        const button = window.launcherButton;
        button.y = 1;
        const control = findChild(button, "launcherButtonControl");
        verify(control !== null);
        verify(waitForRendering(control));
        requestSpy.target = button;

        mouseMove(control, 20, 20);
        tryCompare(control, "hovered", true);
        const tooltip = Array.from(control.data).find(item => item instanceof ToolTip)
            || control.ToolTip.toolTip;
        tryCompare(tooltip, "opened", true, 3000);

        mouseClick(control, 20, 20);
        compare(requestSpy.count, 1);
        mouseClick(control, 20, 20);
        compare(requestSpy.count, 2);
    }

    function test_disabledButtonCannotRequestLauncher() {
        const window = createTemporaryObject(buttonWindowComponent, testCase);
        verify(window !== null);
        const launcherButton = window.launcherButton;
        const control = findChild(launcherButton, "launcherButtonControl");
        verify(control !== null);

        requestSpy.target = launcherButton;
        launcherButton.interactive = false;
        compare(control.enabled, false);
        compare(control.Accessible.ignored, true);
        mouseClick(control);
        compare(requestSpy.count, 0);

        window.destroy();
    }

    function test_themeRolesRemainReadableInBothModes() {
        const window = createTemporaryObject(buttonWindowComponent, testCase);
        verify(window !== null);
        const launcherButton = window.launcherButton;
        const glyph = findChild(launcherButton, "launcherButtonGlyph");
        const dot = findChild(launcherButton, "launcherButtonGlyphDot-0");
        verify(glyph !== null);
        verify(dot !== null);

        ShellTheme.previewMode = "dark";
        wait(0);
        compare(dot.color, ShellTheme.onSurface);

        ShellTheme.previewMode = "light";
        wait(0);
        compare(dot.color, ShellTheme.onSurface);

        ShellTheme.previewMode = "";
        window.destroy();
    }
}
