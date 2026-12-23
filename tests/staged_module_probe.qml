import QtQuick
import QtTest
import HyprShelld.Client
import HyprShelld.UI

TestCase {
    name: "StagedModules"

    Component {
        id: controlComponent

        BarHeightControl {
            value: ConfigClient.barHeight
            minimumValue: ConfigClient.minimumBarHeight
            maximumValue: ConfigClient.maximumBarHeight
            defaultValue: ConfigClient.defaultBarHeight
            busy: ConfigClient.busy
            errorText: ConfigClient.lastErrorMessage
        }
    }

    Component {
        id: runtimeStatusComponent

        ShellRuntimeStatus {
        }
    }

    Component {
        id: launcherButtonComponent

        LauncherButton {
            outputName: "Staged output"
            animationsEnabled: false
        }
    }

    Component {
        id: launcherPanelComponent

        LauncherPanel {
            width: implicitWidth
            height: implicitHeight
            categoryModel: []
            applicationModel: []
            actionModel: []
            shellBorderEnabled: true
            shellBorderWidth: 1
            catalogStatus: "ready"
            animationsEnabled: false
        }
    }

    function test_weatherModulesStartWithoutARequest() {
        compare(WeatherClient.available, false);
        compare(WeatherClient.busy, false);
        compare(Object.keys(WeatherClient.state).length, 0);
        verify(WeatherWidgetSettings.valid(WeatherWidgetSettings.defaults));
        compare(WeatherFormat.temperature(0, "imperial", true),
                (32).toLocaleString(Qt.locale(), "f", 0) + "°F");
        const location = WeatherClient.place(28.54, -81.38);
        compare(location.zone, "America/New_York");
    }

    function test_pluginsLoadFromStagedTree() {
        const control = createTemporaryObject(controlComponent, this);
        verify(control !== null);
        compare(control.value, 40);
        compare(control.minimumValue, 24);
        compare(control.maximumValue, 96);
        compare(CoordinatorClient.healthy, true);
        compare(LauncherController.categoryModel.count, 11);
        compare(LauncherController.categoryModel.get(0).categoryId, "all");
        compare(
            LauncherController.categoryModel.get(10).categoryId,
            "other"
        );
        compare(LauncherController.applicationModel.count, 0);
        compare(
            LauncherController.applicationModel.applicationByDesktopId(
                "missing.desktop"
            ).desktopId,
            undefined
        );
        compare(KeyboardShortcutReferenceModel.available, true);
        compare(KeyboardShortcutReferenceModel.rowCount, 117);
        compare(
            KeyboardShortcutReferenceModel.sourceDigest,
            "47bbde429980d2fa9817c88915cac595ec887573802ed162980613f576b9979d"
        );
        compare(
            KeyboardShortcutReferenceModel.artifactDigest,
            "ee9f5cbe19e4deea91d4640725c14df4153bec6c1e68b11d8770e39c866fc7ba"
        );
        compare(
            KeyboardShortcutReferenceModel.rows[5].chord,
            "SUPER + comma"
        );
        compare(
            KeyboardShortcutReferenceModel.rows[49].action,
            "hl.dsp.focus({ window = \"first\" })"
        );
        compare(
            KeyboardShortcutReferenceModel.rows[104].options.mouse,
            true
        );

        const runtimeStatus = createTemporaryObject(
            runtimeStatusComponent,
            this
        );
        verify(runtimeStatus !== null);
        compare(runtimeStatus.active, false);
        compare(runtimeStatus.available, false);
        compare(runtimeStatus.targetState, "unknown");
        compare(runtimeStatus.searchState, "unknown");

        verify(LauncherController.categoryModel !== null);
        compare(LauncherController.categoryModel.count, 11);
        verify(LauncherController.applicationModel !== null);
        verify(LauncherController.actionModel !== null);

        const launcherPanel = createTemporaryObject(
            launcherPanelComponent,
            this
        );
        verify(launcherPanel !== null);
        compare(launcherPanel.objectName, "launcherPanel");
        compare(launcherPanel.catalogStatus, "ready");

        const launcherButton = createTemporaryObject(
            launcherButtonComponent,
            this
        );
        verify(launcherButton !== null);
        compare(launcherButton.objectName, "launcherButton");
        compare(launcherButton.outputName, "Staged output");
    }
}
