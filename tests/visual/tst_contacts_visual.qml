pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtTest
import HyprShelld.UI
import "../../src/contacts" as Contacts

TestCase {
    id: test
    name: "ContactsVisual"
    when: windowShown

    Component {
        id: harness
        ApplicationWindow {
            id: window
            visible: true
            font.family: ShellTheme.fontFamily
            property alias view: view
            property alias capture: surface
            property var lastOperation: null
            QtObject {
                id: client
                property bool busy: false
                signal finished(var reply)
                function request(operation) {
                    window.lastOperation = operation;
                    busy = true;
                    const items = ["Avery Stone", "Jamie Chen", "Morgan Lee", "Noor Patel", "Quinn Bell"].map((name, i) => ({
                        id: String(i + 1), displayName: name, revision: 1, company: false,
                        firstName: name.split(" ")[0], lastName: name.split(" ")[1],
                        favorite: i === 0, deleted: false, organization: "Shoreline Press",
                        jobTitle: "Art director", notes: "Prefers a text before a call.",
                        privateNote: "Local only", lists: ["Studio"],
                        details: [{type: "birthday", label: "Birthday", value: "--02-29"}],
                        emails: [{label: "Personal", value: name.split(" ")[0].toLowerCase() + "@example.test"},
                                 {label: "Work", value: "studio" + i + "@example.test"}],
                        phones: [{label: "Mobile", value: "+1 313 555 0147"}],
                        addresses: [{label: "Home", value: "27 Harbor Walk\nDetroit, MI 48226"}]
                    }));
                    Qt.callLater(() => {
                        busy = false;
                        if (operation.action === "list")
                            finished({ok: true, items, total: items.length, lists: ["Studio"], smartLists: [], myCardId: "1"});
                        else if (operation.action === "get")
                            finished({ok: true, card: items[1]});
                        else
                            finished({ok: false, error: "Unsaved changes"});
                    });
                    return true;
                }
            }
            Rectangle {
                id: surface
                anchors.fill: parent
                color: ShellTheme.canvas
                Contacts.ContactsView {
                    id: view
                    anchors.fill: parent
                    contacts: client
                }
            }
        }
    }

    function test_linked() {
        const window = createTemporaryObject(harness, null, {width: 960, height: 740});
        const view = window.view;
        tryVerify(() => view.items.length === 5);
        view.selectCard(Object.assign({}, view.items[0], {linkedIds: ["2"]}));
        tryVerify(() => view.sources.length === 2);
        compare(view.displayCard.emails.length, 4);
        verify(!findChild(view, "contactsEdit").visible);
        findChild(view, "contactsSource").activated(2);
        compare(view.sourceCard.displayName, "Jamie Chen");
        compare(view.displayCard.emails.length, 2);
        verify(findChild(view, "contactsEdit").visible);
        view.edit(view.sourceCard);
        compare(findChild(view, "contactFirstName").text, "Jamie");
        view.save();
        compare(window.lastOperation.card.id, "2");
        compare(window.lastOperation.card.privateNote, "Local only");
        compare(window.lastOperation.card.details[0].value, "--02-29");
        compare(window.lastOperation.card.lists, ["Studio"]);
        window.visible = false;
    }

    function test_card_data() {
        const rows = [];
        for (const style of ["fluid", "simple", "structured", "precise"])
            for (const width of [440, 1200])
                rows.push({tag: style + "-" + width, style, width});
        return rows;
    }

    function capture(window, name) {
        window.update();
        verify(waitForRendering(window.view));
        wait(80);
        let saved = false;
        window.capture.grabToImage(result => {
            saved = result.saveToFile("/tmp/hyprshelld-contacts-" + name + ".png");
        });
        tryVerify(() => saved, 5000);
    }

    function test_card(data) {
        const mode = ["fluid", "precise"].includes(data.style) ? "dark" : "light";
        ShellTheme.previewMode = mode;
        ShellTheme.appearanceProvider = {controlStyle: data.style, appearanceMode: mode,
            appearanceAutomationSource: "desktop", scheduledAppearanceMode: ""};
        ControlMetrics.active = true;
        const window = createTemporaryObject(harness, null, {width: data.width, height: 800});
        verify(window);
        const view = window.view;
        tryVerify(() => view.items.length === 5);
        view.selectCard(view.items[0]);
        tryVerify(() => !!view.selected);
        compare(view.selected.displayName, "Avery Stone");
        capture(window, data.tag);
        view.edit(view.selected);
        tryCompare(view, "editing", true);
        const field = findChild(view, "contactFirstName");
        verify(field);
        compare(field.text, "Avery");
        capture(window, "edit-" + data.tag);
        field.forceActiveFocus();
        keyClick(Qt.Key_End);
        keyClick(Qt.Key_X);
        tryCompare(view, "unsavedChanges", true);
        view.save();
        tryVerify(() => window.lastOperation.action === "save");
        compare(window.lastOperation.card.emails.length, 2);
        compare(window.lastOperation.card.addresses[0].value, "27 Harbor Walk\nDetroit, MI 48226");
        wait(25);
        verify(view.editing);
        verify(view.unsavedChanges);
        window.visible = false;
    }

    function cleanup() {
        ShellTheme.appearanceProvider = null;
        ShellTheme.previewMode = "";
        ControlMetrics.active = false;
    }
}
