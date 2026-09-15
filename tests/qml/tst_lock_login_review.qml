pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtTest
import HyprShelld.UI
import "../../src/settings" as Settings

TestCase {
    id: testCase
    name: "LockLoginReview"
    when: windowShown
    Component { id: harness; LockLoginHarness {} }
    Component { id: typography; Settings.SharedTypographyCard {} }
    Component { id: timeWidget; TimeWidget { clockRunning: false } }

    function cleanup() { ShellTime.preferenceProvider = null; }

    function test_sharedSecondsDoNotDependOnWidgetPresence() {
        const window = createTemporaryObject(harness, testCase);
        ShellTime.preferenceProvider = window.configuration;
        window.configuration.timeShowSeconds = true;
        const preview = findChild(window.page, "lockLoginPreview");
        const sample = new Date(2026, 8, 14, 9, 7, 13);
        const expected = "09:07:13";
        compare(preview.formatClock(sample, true), expected);
        const widget = timeWidget.createObject(window.contentItem, {currentTime: sample});
        verify(widget !== null);
        compare(widget.displayText, expected);
        widget.visible = false;
        compare(preview.formatClock(sample, true), expected);
        widget.destroy();
        wait(0);
        compare(preview.formatClock(sample, true), expected);
        window.configuration.timeShowSeconds = false;
        compare(preview.formatClock(sample, false), "09:07");
    }

    function test_physicalPositionsDoNotMirrorWithSettingsLanguage() {
        const window = createTemporaryObject(harness, testCase);
        const preview = findChild(window.page, "lockLoginPreview");
        window.page.move("clock", 30, 24);
        const before = JSON.stringify(preview.geometry);
        window.page.LayoutMirroring.enabled = true;
        window.page.LayoutMirroring.childrenInherit = true;
        compare(JSON.stringify(preview.geometry), before);
        for (const name of ["clock", "avatar", "authentication", "controls"]) {
            const element = findChild(preview, "lockPreviewElement-" + name);
            compare(element.x, preview.geometry[name].x);
            compare(element.y, preview.geometry[name].y);
        }
    }

    function childWithText(item, text) {
        if (item.text !== undefined && item.text === text) return item;
        for (const child of item.children || []) {
            const found = childWithText(child, text);
            if (found) return found;
        }
        return null;
    }

    function test_authenticationBorderDoesNotChangeContentSpace() {
        const window = createTemporaryObject(harness, testCase);
        verify(window !== null);
        window.configuration.shellBorderWidth = 0;
        const preview = findChild(window.page, "lockLoginPreview");
        const authentication = findChild(preview, "lockPreviewElement-authentication");
        const label = childWithText(authentication, "Password");
        verify(label !== null);
        const contentWidth = label.width - label.leftPadding - label.rightPadding;
        window.configuration.shellBorderWidth = 20;
        compare(label.width - label.leftPadding - label.rightPadding, contentWidth);
    }

    function test_lockSaveReplyBeforeProjectionIsNotAnExternalConflict() {
        const window = createTemporaryObject(harness, testCase);
        verify(window !== null);
        const config = window.configuration;
        const page = window.page;
        config.autoAccept = false;
        page.move("clock", 30, 24);
        page.save();
        verify(page.saving);
        const accepted = page.copy(config.lastSaved);

        // A mutation acknowledgement is not necessarily the same callback as
        // applying PropertiesChanged. Keep the successful write's identity.
        config.busy = false;
        config.lockLoginMutationFinished(true, "2");
        config.lockLoginSettings = accepted;
        config.revisionToken = "2";
        config.revisionChanged();

        compare(page.externalChangeWhileEditing, false);
        compare(page.draftDirty, false);
        compare(page.draft.clock.offsetX, 30);
        compare(page.draftRevision, "2");
    }

    function test_typographySaveReplyBeforeProjectionIsNotAnExternalConflict() {
        const window = createTemporaryObject(harness, testCase);
        verify(window !== null);
        const config = window.configuration;
        const card = createTemporaryObject(typography, window.contentItem, {
            configuration: config, width: 380
        });
        verify(card !== null);
        card.draftFont = "Manrope";
        card.draftIcons = "Adwaita";
        // The shared fixture accepts typography synchronously, so exercise
        // the editor's identical in-flight state and public reply signals.
        card.saving = true;
        config.busy = true;
        config.busy = false;
        config.sharedTypographyMutationFinished(true, "2");
        config.fontFamily = "Manrope";
        config.iconTheme = "Adwaita";
        config.sharedTypographyChanged();
        config.revisionToken = "2";
        config.revisionChanged();

        compare(card.conflict, false);
        compare(card.dirty, false);
        compare(card.draftFont, "Manrope");
        compare(card.draftIcons, "Adwaita");
        compare(card.revision, "2");
    }
}
