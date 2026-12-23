pragma ComponentBehavior: Bound

import QtCore
import QtQuick
import QtQuick.Controls
import QtTest
import HyprShelld.UI
import "../../src/settings" as Settings

TestCase {
    id: test
    name: "FilePreferences"
    when: windowShown

    Component {
        id: fixture
        ApplicationWindow {
            id: host
            width: 820
            height: 780
            visible: true
            palette: ShellPalette {}
            property alias page: page
            property alias store: store
            property alias shortcuts: shortcuts
            property string styleName: "simple"
            property int backs: 0
            QtObject {
                id: appearance
                property string controlStyle: host.styleName
                property string appearanceMode: "dark"
                property string appearanceAutomationSource: "desktop"
                property string scheduledAppearanceMode: ""
                property bool available: false
            }
            Binding { target: ShellTheme; property: "appearanceProvider"; value: appearance }
            Binding { target: ControlMetrics; property: "active"; value: true }
            Binding { target: ControlMetrics; property: "animationsEnabled"; value: false }
            QtObject {
                id: store
                readonly property var defaults: ({
                    secretEnabled: false, secretSidebar: false, secretIdle: 10,
                    startup: "home", startupFolder: "", split: false, splitOrientation: "auto",
                    view: "list", sort: "name", descending: false, foldersFirst: true, zoom: 100,
                    size: true, modified: true, type: false, owner: false, permissions: false,
                    remember: false, singleClick: false, searchType: "any", searchDate: "any",
                    thumbnails: true, images: true, videos: true, imageLimit: 96, videoLimit: 65536
                })
                property var values: defaults
                property int folderCount: 2
                property string error: ""
                property bool readOnly: false
                property int secretOpens: 0
                function openSecretFolder() { ++secretOpens; }
                function apply(changes) {
                    if (readOnly) {
                        error = "Cannot save Files settings.";
                        return false;
                    }
                    values = Object.assign({}, values, changes);
                    clearError();
                    return true;
                }
                function reset() { values = defaults; }
                function clearFolders() { folderCount = 0; }
                function chooseFolder(url) {
                    return apply({startup: "folder", startupFolder: url.toString().slice("file://".length)});
                }
                function clearError() { error = ""; }
            }
            QtObject {
                id: shortcuts
                property var items: [
                    {address: "smb://studio.local/Photos", label: "Studio photos"},
                    {address: "smb://archive.local/Photos", label: "Archived photos"}
                ]
                property string error: ""
                function rename(address, label) {
                    items = items.map(item => item.address === address ? {address, label} : item);
                    return true;
                }
                function remove(address) {
                    items = items.filter(item => item.address !== address);
                    return true;
                }
            }
            Settings.FilesSettingsPage {
                id: page
                anchors.fill: parent
                preferences: store
                pins: shortcuts
                onBackRequested: host.backs++
            }
        }
    }

    function setup(properties = {}) {
        const host = createTemporaryObject(fixture, null, properties);
        verify(host);
        host.requestActivate();
        tryCompare(host, "active", true);
        verify(waitForRendering(host.page));
        return host;
    }

    function control(host, key) {
        return field(host, "file-" + key);
    }

    function field(host, name) {
        const item = findChild(host.page, name);
        verify(item, name);
        return item;
    }

    function choose(host, key, index, value) {
        const choice = control(host, key);
        verify(choice.visible && choice.enabled, key);
        choice.select(index);
        compare(host.store.values[key], value);
        compare(choice.currentIndex, index);
    }

    function toggle(host, key) {
        const item = control(host, key);
        const previous = host.store.values[key];
        verify(item.visible && item.enabled, key);
        compare(item.checked, previous);
        item.click();
        compare(host.store.values[key], !previous);
        compare(item.checked, !previous);
    }

    function capture(host, suffix) {
        if (!Qt.application.arguments.includes("files-captures"))
            return;
        const target = StandardPaths.writableLocation(StandardPaths.TempLocation)
            + "/files-settings-" + host.styleName + "-" + suffix + ".png";
        wait(50);
        let saved = false;
        verify(host.page.grabToImage(result => { saved = result.saveToFile(Qt.resolvedUrl(target)); }));
        tryVerify(() => saved, 3000, target);
    }

    function test_styles_data() {
        return ["simple", "fluid", "structured", "precise"].map(style => ({tag: style}));
    }

    function test_styles(data) {
        const host = setup({styleName: data.tag});
        compare(ShellTheme.controlStyle, data.tag);
        toggle(host, "split");
        choose(host, "splitOrientation", 1, "horizontal");
        capture(host, "startup");
        choose(host, "splitOrientation", 2, "vertical");
        choose(host, "startup", 2, "restore");
        choose(host, "view", 1, "grid");
        choose(host, "sort", 2, "modified");
        choose(host, "zoom", 2, 125);
        toggle(host, "descending");
        toggle(host, "singleClick");
        toggle(host, "foldersFirst");
        toggle(host, "size");
        toggle(host, "modified");
        toggle(host, "type");
        toggle(host, "owner");
        toggle(host, "permissions");
        toggle(host, "remember");
        const manage = field(host, "manageSecretFolder");
        verify(!manage.visible);
        toggle(host, "secretEnabled");
        verify(manage.visible && control(host, "secretIdle").visible);
        toggle(host, "secretSidebar");
        const idle = control(host, "secretIdle");
        compare(idle.value, 10);
        compare(idle.from, 1);
        compare(idle.to, 120);
        idle.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Up);
        compare(host.store.values.secretIdle, 11);
        manage.click();
        compare(host.store.secretOpens, 1);
        toggle(host, "secretEnabled");
        verify(!manage.visible && !idle.visible);
        compare(host.store.folderCount, 2);
        choose(host, "searchType", 2, "image");
        choose(host, "searchDate", 2, "week");
        const scroll = field(host, "filesSettingsScroll").contentItem;
        scroll.contentY = control(host, "searchType").mapToItem(scroll.contentItem, 0, 0).y - 120;
        capture(host, "search");
        scroll.contentY = Math.max(0, scroll.contentHeight - scroll.height);
        capture(host, "shares");
        field(host, "filesBack").click();
        compare(host.backs, 1);
    }

    function test_previews() {
        const host = setup();
        const image = control(host, "imageLimit");
        const video = control(host, "videoLimit");
        compare(image.to, 96);
        compare(video.to, 65536);
        image.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Down);
        compare(host.store.values.imageLimit, 95);
        video.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Down);
        compare(host.store.values.videoLimit, 65535);
        toggle(host, "images");
        verify(!image.enabled && video.enabled);
        choose(host, "thumbnails", 1, false);
        verify(!control(host, "images").enabled && !control(host, "videos").enabled);
        verify(!image.enabled && !video.enabled);
        choose(host, "thumbnails", 0, true);
        verify(!image.enabled && video.enabled);
        toggle(host, "images");
        toggle(host, "videos");
        verify(image.enabled && !video.enabled);
        compare(image.value, 95);
        compare(video.value, 65535);
    }

    function test_failedSaveRestoresControls() {
        const host = setup();
        host.store.readOnly = true;
        control(host, "split").click();
        verify(!control(host, "split").checked);
        control(host, "view").select(3);
        compare(control(host, "view").currentIndex, 0);
        compare(host.store.error, "Cannot save Files settings.");
        host.store.readOnly = false;
        choose(host, "view", 3, "gallery");
        compare(host.store.error, "");
        host.store.apply({split: true, view: "columns"});
        verify(control(host, "split").checked);
        compare(control(host, "view").currentIndex, 2);
    }

    function confirm(host, button, accept) {
        const dialog = field(host, "filesConfirm");
        field(host, button).click();
        tryCompare(dialog, "opened", true);
        if (accept)
            dialog.accept();
        else
            dialog.reject();
        tryCompare(dialog, "visible", false);
    }

    function test_resetKeepsOverridesAndShares() {
        const host = setup();
        toggle(host, "split");
        choose(host, "searchDate", 1, "today");
        confirm(host, "filesReset", false);
        verify(host.store.values.split);
        confirm(host, "filesReset", true);
        compare(host.store.values, host.store.defaults);
        verify(!control(host, "split").checked);
        compare(control(host, "searchDate").currentIndex, 0);
        compare(host.store.folderCount, 2);
        confirm(host, "clearFolderViews", false);
        compare(host.store.folderCount, 2);
        confirm(host, "clearFolderViews", true);
        compare(host.store.folderCount, 0);
        verify(!field(host, "clearFolderViews").visible);
        compare(host.shortcuts.items.length, 2);
    }

    function test_openShareLoginsKeepsPins() {
        const host = setup();
        const pins = JSON.stringify(host.shortcuts.items);
        const link = field(host, "filesShareCredentials");
        let opens = 0;
        host.page.credentialsRequested.connect(() => ++opens);
        link.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Space);
        compare(opens, 1);
        compare(JSON.stringify(host.shortcuts.items), pins);
    }

    function test_renameAndRemoveOnlySelectedShare() {
        const host = setup();
        const first = host.shortcuts.items[0];
        const address = host.shortcuts.items[1].address;
        const label = field(host, "pinLabel-" + address);
        const save = field(host, "pinSave-" + address);
        verify(!save.enabled);
        label.text = "   ";
        verify(!save.enabled);
        label.text = "Family archive";
        verify(save.enabled);
        label.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Return);
        tryCompare(host.shortcuts.items[1], "label", "Family archive");
        compare(host.shortcuts.items[0], first);
        confirm(host, "pinRemove-" + address, false);
        compare(host.shortcuts.items.length, 2);
        confirm(host, "pinRemove-" + address, true);
        compare(host.shortcuts.items, [first]);
        compare(host.store.folderCount, 2);
    }
}
