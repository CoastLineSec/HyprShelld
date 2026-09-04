pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window
import QtTest
import HyprShelld.UI
import "../../src/settings" as Settings

TestCase {
    id: testCase

    name: "LauncherSettingsPage"
    when: windowShown

    readonly property var applications: [
        {
            desktopId: "org.example.Terminal.desktop",
            name: "Terminal",
            genericName: "Terminal Emulator",
            comment: "Run commands",
            iconSource: ""
        },
        {
            desktopId: "org.example.Editor.desktop",
            name: "Text Editor",
            genericName: "Source editor",
            comment: "Edit text files",
            iconSource: ""
        },
        {
            desktopId: "org.example.Browser.desktop",
            name: "Web Browser",
            genericName: "Browser",
            comment: "Browse the web",
            iconSource: ""
        }
    ]

    Component {
        id: windowComponent

        Window {
            id: host

            property alias page: launcherPage
            property var authorityFavorites: [
                "org.example.Terminal.desktop",
                "org.example.Missing.desktop"
            ]
            property var catalogApplications: testCase.applications

            width: 1040
            height: 820
            visible: true

            Settings.LauncherSettingsPage {
                id: launcherPage

                anchors.fill: parent
                favoriteDesktopIds: host.authorityFavorites
                applicationModel: host.catalogApplications
                catalogStatus: "ready"
                shellBorderEnabled: true
                shellBorderWidth: 1
                catalogGeneration: 7
                catalogFilterText: ""
                configAvailable: true
                active: false
                animationsEnabled: false
            }
        }
    }

    SignalSpy {
        id: saveSpy
        signalName: "saveRequested"
    }

    SignalSpy {
        id: resetSpy
        signalName: "resetRequested"
    }

    SignalSpy {
        id: filterSpy
        signalName: "filterRequested"
    }

    SignalSpy {
        id: beginSpy
        signalName: "sessionBeginRequested"
    }

    SignalSpy {
        id: endSpy
        signalName: "sessionEndRequested"
    }

    SignalSpy {
        id: sharedBorderSettingsSpy
        signalName: "sharedBorderSettingsRequested"
    }

    function createWindow(properties) {
        const window = createTemporaryObject(
            windowComponent,
            testCase,
            properties || {}
        );
        verify(window !== null);
        waitForRendering(window.page);
        wait(0);
        saveSpy.target = window.page;
        resetSpy.target = window.page;
        filterSpy.target = window.page;
        beginSpy.target = window.page;
        endSpy.target = window.page;
        sharedBorderSettingsSpy.target = window.page;
        saveSpy.clear();
        resetSpy.clear();
        filterSpy.clear();
        beginSpy.clear();
        endSpy.clear();
        sharedBorderSettingsSpy.clear();
        return window;
    }

    function cleanup() {
        saveSpy.target = null;
        resetSpy.target = null;
        filterSpy.target = null;
        beginSpy.target = null;
        endSpy.target = null;
        sharedBorderSettingsSpy.target = null;
    }

    function clickItem(item) {
        verify(item !== null);
        mouseClick(item, item.width / 2, item.height / 2);
    }

    function test_preservesAndSurfacesMissingDesktopIds() {
        const window = createWindow();
        const page = window.page;

        compare(page.draftFavoriteDesktopIds.length, 2);
        compare(
            String(page.draftFavoriteDesktopIds[1]),
            "org.example.Missing.desktop"
        );
        tryCompare(page, "fullCatalogObserved", true);
        compare(page.missingFavoriteCount, 1);

        const missingRow = findChild(
            page,
            "launcherFavoriteRow-org.example.Missing.desktop"
        );
        verify(missingRow !== null);
        const repair = findChild(page, "repairLauncherFavorite-1");
        verify(repair !== null);
        compare(repair.visible, true);

        window.destroy();
    }

    function test_sharedBorderStatusUsesThemeRoleAndRoutesToSingleWriter() {
        const window = createWindow();
        const page = window.page;
        const card = findChild(page, "launcherSharedBorderCard");
        const swatch = findChild(page, "launcherSharedBorderSwatch");
        const status = findChild(page, "launcherSharedBorderStatus");
        const description = findChild(
            page,
            "launcherSharedBorderDescription"
        );
        const open = findChild(page, "openSharedBorderSettingsButton");
        verify(card !== null);
        verify(swatch !== null);
        verify(status !== null);
        verify(description !== null);
        verify(open !== null);
        compare(page.renderedShellBorderWidth, 1);
        compare(status.text, "On · 1 px · Theme color");
        compare(swatch.color, ShellTheme.shellBorder);
        verify(description.text.includes("content padding stays unchanged"));

        clickItem(open);
        compare(sharedBorderSettingsSpy.count, 1);

        page.shellBorderWidth = 5;
        compare(page.renderedShellBorderWidth, 5);
        compare(status.text, "On · 5 px · Theme color");
        page.shellBorderEnabled = false;
        compare(page.renderedShellBorderWidth, 0);
        compare(status.text, "Off · 5 px retained");

        window.destroy();
    }

    function test_addReorderRemoveAndSaveExactOrder() {
        const window = createWindow({
            authorityFavorites: ["org.example.Terminal.desktop"]
        });
        const page = window.page;
        tryCompare(page, "fullCatalogObserved", true);

        clickItem(findChild(
            page,
            "launcherApplicationChoice-org.example.Editor.desktop"
        ));
        compare(page.draftFavoriteDesktopIds.length, 2);
        compare(
            String(page.draftFavoriteDesktopIds[1]),
            "org.example.Editor.desktop"
        );
        compare(page.draftDirty, true);

        clickItem(findChild(page, "moveLauncherFavoriteUp-1"));
        compare(
            String(page.draftFavoriteDesktopIds[0]),
            "org.example.Editor.desktop"
        );

        clickItem(findChild(page, "removeLauncherFavorite-1"));
        compare(page.draftFavoriteDesktopIds.length, 1);
        compare(
            String(page.draftFavoriteDesktopIds[0]),
            "org.example.Editor.desktop"
        );

        page.submitSave();
        compare(saveSpy.count, 1);
        const submitted = saveSpy.signalArguments[0][0];
        compare(submitted.length, 1);
        compare(String(submitted[0]), "org.example.Editor.desktop");

        window.destroy();
    }

    function test_duplicateAndLimitAreSafe() {
        const window = createWindow({
            authorityFavorites: ["org.example.Terminal.desktop"]
        });
        const page = window.page;
        tryCompare(page, "fullCatalogObserved", true);

        page.chooseApplication("org.example.Terminal.desktop");
        compare(page.draftFavoriteDesktopIds.length, 1);
        verify(page.localOperationError.includes("already"));

        page.maximumFavorites = 1;
        page.chooseApplication("org.example.Editor.desktop");
        compare(page.draftFavoriteDesktopIds.length, 1);
        verify(page.localOperationError.includes("limit"));

        window.destroy();
    }

    function test_missingFavoriteCanBeRepairedInPlace() {
        const window = createWindow();
        const page = window.page;
        tryCompare(page, "fullCatalogObserved", true);

        clickItem(findChild(page, "repairLauncherFavorite-1"));
        compare(page.pickerMode, "replace");
        compare(page.replacementIndex, 1);

        clickItem(findChild(
            page,
            "launcherApplicationChoice-org.example.Editor.desktop"
        ));
        compare(page.pickerMode, "add");
        compare(page.replacementIndex, -1);
        compare(
            String(page.draftFavoriteDesktopIds[1]),
            "org.example.Editor.desktop"
        );
        compare(page.missingFavoriteCount, 0);

        window.destroy();
    }

    function test_externalChangeRequiresExplicitConflictChoice() {
        const window = createWindow({
            authorityFavorites: ["org.example.Terminal.desktop"]
        });
        const page = window.page;
        page.chooseApplication("org.example.Editor.desktop");
        compare(page.draftDirty, true);

        window.authorityFavorites = ["org.example.Browser.desktop"];
        tryCompare(page, "externalChangeWhileEditing", true);
        compare(page.saveEnabled, false);
        compare(page.draftFavoriteDesktopIds.length, 2);

        page.keepDraftAgainstExternal();
        compare(page.externalChangeWhileEditing, false);
        compare(page.draftDirty, true);
        compare(
            String(page.trustedFavoriteDesktopIds[0]),
            "org.example.Browser.desktop"
        );

        window.authorityFavorites = ["org.example.Editor.desktop"];
        tryCompare(page, "externalChangeWhileEditing", true);
        page.loadExternalFavorites();
        compare(page.externalChangeWhileEditing, false);
        compare(page.draftDirty, false);
        compare(page.draftFavoriteDesktopIds.length, 1);
        compare(
            String(page.draftFavoriteDesktopIds[0]),
            "org.example.Editor.desktop"
        );

        window.destroy();
    }

    function test_operationFailureKeepsDraftAndResetIsExplicit() {
        const window = createWindow({
            authorityFavorites: ["org.example.Terminal.desktop"]
        });
        const page = window.page;
        page.chooseApplication("org.example.Editor.desktop");
        page.submitSave();
        compare(saveSpy.count, 1);
        compare(page.pendingOperation, "save");

        page.operationErrorText = "Permission denied";
        tryCompare(page, "pendingOperation", "");
        compare(page.draftDirty, true);
        compare(page.localOperationError, "Permission denied");

        page.operationErrorText = "";
        page.submitReset();
        compare(resetSpy.count, 1);
        compare(page.pendingOperation, "reset");

        window.destroy();
    }

    function test_filterAndSessionSignalsAreBoundToActiveLifetime() {
        const window = createWindow();
        const page = window.page;

        page.active = true;
        compare(beginSpy.count, 1);
        page.active = true;
        compare(beginSpy.count, 1);

        const filter = findChild(page, "launcherApplicationFilter");
        verify(filter !== null);
        filter.forceActiveFocus();
        keyClick(Qt.Key_E);
        keyClick(Qt.Key_D);
        keyClick(Qt.Key_I);
        keyClick(Qt.Key_T);
        verify(filterSpy.count > 0);
        compare(
            String(filterSpy.signalArguments[filterSpy.count - 1][0]),
            "edit"
        );

        page.active = false;
        compare(endSpy.count, 1);
        page.active = false;
        compare(endSpy.count, 1);

        window.destroy();
    }
}
