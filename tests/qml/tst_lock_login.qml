pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtTest
import HyprShelld.UI
import "../../src/settings" as Settings

TestCase {
    id: testCase
    name: "LockLoginSettings"
    when: windowShown
    Component { id: harness; LockLoginHarness {} }
    Component { id: typography; Settings.SharedTypographyCard {} }
    function fixture(properties = {}) {
        const window = createTemporaryObject(harness, testCase, properties);
        verify(window !== null);
        ShellTime.preferenceProvider = window.configuration;
        waitForRendering(window.page);
        return window;
    }
    function cleanup() {
        ShellTime.preferenceProvider = null;
        ShellTheme.previewMode = "";
    }
    function reveal(page, control) {
        const scroll = findChild(page, "lockLoginOptions");
        const flickable = scroll.contentItem;
        const point = control.mapToItem(flickable.contentItem, 0, 0);
        flickable.contentY = Math.max(0, Math.min(point.y - 8, flickable.contentHeight - flickable.height));
        waitForRendering(page);
        verify(control.mapToItem(flickable, 0, 0).y >= 0);
        verify(control.mapToItem(flickable, 0, control.height).y <= flickable.height + 1);
    }
    Component {
        id: notifications
        Settings.NotificationsPage {
            anchors.fill: parent
            historyEnabled: false
            historySupported: false
            serviceAvailable: false
            busy: false
        }
    }

    function test_notificationPrivacyLinkPreservesTheCurrentChoice() {
        const window = fixture({width: 620, height: 480});
        const page = window.page;
        const toggle = findChild(page, "hideLockScreenNotificationsSwitch");
        const viewport = findChild(page, "lockLoginOptions").contentItem;
        const source = createTemporaryObject(notifications, window.contentItem);
        const receiver = findChild(source, "notificationReceiver");
        verify(receiver && receiver.text.length > 0);
        const link = findChild(source, "notificationLockPrivacy");
        let opens = 0;
        source.lockPrivacyRequested.connect(() => ++opens);
        verify(link.enabled);
        link.forceActiveFocus();
        keyClick(Qt.Key_Space);
        compare(opens, 1);
        source.visible = false;
        for (const available of [true, false]) {
            window.configuration.lockNotificationPrivacySupported = available;
            viewport.contentY = 0;
            waitForRendering(page);
            page.revealNotificationPrivacy();
            tryVerify(() => {
                const y = toggle.mapToItem(viewport, 0, 0).y;
                return y >= 0 && y + toggle.height <= viewport.height;
            });
            if (available)
                tryVerify(() => toggle.activeFocus);
            compare(toggle.enabled, available);
            verify(window.configuration.hideLockScreenNotifications);
            compare(window.configuration.saveCount, 0);
        }
    }

    function test_privateNotificationSwitchIsIndependentOfTheLayoutDraft() {
        const window = fixture();
        const toggle = findChild(window.page, "hideLockScreenNotificationsSwitch");
        verify(toggle.checked);
        window.page.move("clock", 20, 0);
        verify(window.page.draftDirty);
        reveal(window.page, toggle);
        mouseClick(toggle);
        compare(window.configuration.hideLockScreenNotifications, false);
        verify(!toggle.checked);
        compare(window.configuration.saveCount, 0);
        verify(window.page.draftDirty);
        verify(!window.page.externalChangeWhileEditing);
        toggle.forceActiveFocus();
        keyClick(Qt.Key_Space);
        verify(toggle.checked);
        window.configuration.hideLockScreenNotifications = false;
        window.configuration.lockNotificationPrivacySupported = false;
        verify(!toggle.enabled);
        verify(toggle.checked);
    }
    function test_openIsReadOnlyAndDefaultGeometryValid() {
        const window = fixture();
        compare(window.configuration.saveCount, 0);
        compare(window.runtime.requestCount, 0);
        compare(window.page.draftDirty, false);
        compare(window.page.layoutError, "");
        const layout = LockLayout.geometry(window.page.draft, 960, 540, 20);
        compare(layout.authentication.width - layout.authenticationBody.width, 40);
        compare(layout.authentication.height - layout.authenticationBody.height, 40);
        compare(layout.authenticationReserved.height - layout.authentication.height, 72);
    }
    function test_personalPreviewUsesSavedWallpaperFit_data() {
        const rows = [];
        for (const mode of ["lock", "login"])
            for (const fit of ["cover", "contain", "tile"])
                rows.push({tag: mode + "-" + fit, mode, fit});
        return rows;
    }
    function test_personalPreviewUsesSavedWallpaperFit(data) {
        const window = fixture();
        const preview = findChild(window.page, "lockLoginPreview");
        const wallpaper = findChild(window.page, "lockPreviewWallpaper");
        window.configuration.wallpaperSupported = true;
        window.configuration.wallpaperSettings = ({enabled: true, default: {fit: data.fit}});
        window.page.previewMode = data.mode;
        compare(preview.wallpaperFit, data.fit);
        compare(wallpaper.fillMode, data.fit === "contain" ? Image.PreserveAspectFit
            : data.fit === "tile" ? Image.Tile : Image.PreserveAspectCrop);
        window.configuration.wallpaperSettings = ({enabled: true, default: {fit: "contain"}});
        compare(preview.wallpaperFit, "contain");
        window.configuration.wallpaperSupported = false;
        compare(preview.wallpaperFit, "cover");
        compare(window.configuration.saveCount, 0);
    }
    function test_explicitSaveRoundTrip() {
        const window = fixture();
        window.page.move("clock", 36, 24);
        window.page.change("backgroundDim", 0.5);
        verify(window.page.draftDirty);
        compare(window.configuration.saveCount, 0);
        const save = findChild(window.page, "saveLockLogin");
        reveal(window.page, save);
        mouseClick(save);
        compare(window.configuration.saveCount, 1);
        compare(window.configuration.expectedRevision, "1");
        compare(window.configuration.lockLoginSettings.clock.offsetX, 36);
        compare(window.page.draftDirty, false);
        compare(window.page.saving, false);
    }
    function test_invalidPlacementCannotSave() {
        const window = fixture();
        const avatar = window.page.copy(window.page.draft.avatar);
        window.page.change("clock", avatar);
        verify(window.page.layoutError.length > 0);
        verify(!findChild(window.page, "saveLockLogin").enabled);
        window.page.save();
        compare(window.configuration.saveCount, 0);
        // Invalid drafts retain the intended placement in the preview.
        const raw = LockLayout.geometry(window.page.draft, 960, 540, 5);
        compare(raw.clock.y + raw.clock.height / 2, raw.avatar.y + raw.avatar.height / 2);
    }
    function test_revisionAndConflictPreserveDraft() {
        const window = fixture();
        window.page.move("clock", 30, 24);
        window.configuration.revisionToken = "2";
        window.configuration.revisionChanged();
        compare(window.page.draftRevision, "2");
        compare(window.page.externalChangeWhileEditing, false);
        const newer = LockLayout.defaults();
        newer.backgroundDim = 0.6;
        window.configuration.lockLoginSettings = newer;
        verify(window.page.externalChangeWhileEditing);
        compare(window.page.draft.clock.offsetX, 30);
        verify(!window.page.editable);
        const discard = findChild(window.page, "discardLockLogin");
        reveal(window.page, discard);
        mouseClick(discard);
        compare(window.page.draft.backgroundDim, 0.6);
        compare(window.page.draftDirty, false);
        compare(window.configuration.saveCount, 0);
    }
    function test_failureAndReconnectDoNotLoseEdits() {
        const window = fixture();
        window.configuration.autoAccept = false;
        window.page.move("clock", 40, 24);
        window.page.save();
        verify(!window.page.editable);
        window.configuration.fail();
        verify(window.page.draftDirty);
        compare(window.page.errorText, "Fixture save failed");
        window.configuration.available = false;
        verify(!window.page.editable);
        window.configuration.available = true;
        compare(window.page.draft.clock.offsetX, 40);
        verify(window.page.draftDirty);
    }
    function test_resetIsDraftAndLockNeedsExplicitClick() {
        const window = fixture();
        window.page.move("clock", 30, 24);
        const reset = findChild(window.page, "resetLockLogin");
        reveal(window.page, reset);
        mouseClick(reset);
        compare(window.page.draftDirty, false);
        compare(window.configuration.saveCount, 0);
        const lock = findChild(window.page, "lockNowButton");
        mouseClick(lock);
        compare(window.runtime.requestCount, 1);
        verify(!lock.enabled);
        window.runtime.requestPending = false;
        window.runtime.runtimeStatus = "running";
        verify(!lock.enabled);
    }
    function test_dragChangesDraftOnly() {
        const window = fixture();
        const preview = findChild(window.page, "lockLoginPreview");
        const element = findChild(preview, "lockPreviewElement-clock");
        verify(element !== null);
        mouseDrag(element, element.width / 2, element.height / 2, 20, 0);
        verify(window.page.draftDirty);
        verify(window.page.draft.clock.offsetX > 0);
        compare(window.configuration.saveCount, 0);
    }
    function test_minimumWindow_data() {
        const rows = [];
        for (const mode of ["light", "dark"])
            for (const rtl of [false, true]) rows.push({tag: mode + (rtl ? "-rtl" : "-ltr"), mode, rtl});
        return rows;
    }
    function test_minimumWindow(data) {
        ShellTheme.previewMode = data.mode;
        const window = fixture({width: 423, height: 480});
        window.page.LayoutMirroring.enabled = data.rtl;
        window.page.LayoutMirroring.childrenInherit = true;
        const options = findChild(window.page, "lockLoginOptions");
        verify(options.height >= 100);
        verify(options.contentItem.contentWidth <= options.width + 1);
        const x = findChild(window.page, "lockOffsetX");
        reveal(window.page, x);
        verify(x.height >= 44);
        const reset = findChild(window.page, "resetLockLogin");
        reveal(window.page, reset);
        verify(reset.height >= 44);
        const preview = findChild(window.page, "lockLoginPreview");
        const geometry = LockLayout.geometry(window.page.draft, 960, 540, 5);
        compare(findChild(preview, "lockPreviewElement-clock").x, geometry.clock.x);
        verify(preview.height > 70);
    }
    function test_typographyHasExplicitSaveAndConflicts() {
        const window = fixture();
        const card = createTemporaryObject(typography, window.contentItem, {
            configuration: window.configuration, width: 380
        });
        verify(card !== null);
        card.draftFont = "Manrope";
        verify(card.dirty);
        compare(window.configuration.saveCount, 0);
        card.save();
        compare(window.configuration.fontFamily, "Manrope");
        compare(card.dirty, false);
        card.draftIcons = "Adwaita";
        window.configuration.fontFamily = "Noto Sans";
        window.configuration.sharedTypographyChanged();
        verify(card.conflict);
        compare(card.draftIcons, "Adwaita");
        verify(!card.editable);
        card.load();
        compare(card.draftFont, "Noto Sans");
        compare(card.conflict, false);
    }
}
