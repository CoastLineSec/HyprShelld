pragma ComponentBehavior: Bound

import QtQuick
import QtTest
import HyprShelld.UI

TestCase {
    id: testCase
    name: "EmailHtml"
    when: windowShown

    Component {
        id: harness
        EmailWindowFixture {}
    }

    function cleanup() {
        ShellTheme.appearanceProvider = null;
        ShellTheme.previewMode = "";
        ControlMetrics.active = false;
        compare(testListener.connections(), 0);
    }

    function openWindow() {
        ControlMetrics.active = true;
        const window = createTemporaryObject(harness, testCase);
        verify(window !== null);
        const mail = window.mail;
        window.view.htmlAvailable = true;
        const roles = ["inbox", "sent", "trash", "junk"];
        mail.profiles = ["All Inboxes", "All Sent", "All Trash", "All Junk", "CoastLine", "Studio"].map((accountName, index) =>
            ({profileId: "account" + index, accountName, unified: index < roles.length, role: roles[index] || "",
              syncEligible: true, unread: index === roles.length ? 2 : index === roles.length + 1 ? 1 : 0, statusText: "Headers available"}));
        mail.folders = [{profileId: "account0", folderId: "inboxes", name: "All Inboxes", role: "inbox"}];
        mail.messages = [
            ["Avery Stone", "Your print workshop reservation", "10:42", "Studio", "Workshops"],
            ["Morgan Lee", "Lakefront studies", "Yesterday", "CoastLine", "Inbox"],
            ["Calendard", "This week at a glance", "Monday", "CoastLine", "Inbox"],
            ["Studio", "Color proofs for the exhibition", "Sep 22", "Studio", "Creative"]
        ].map((entry, index) => ({
            profileId: "account0", folderId: "inboxes", messageId: "note" + index, metadataOnly: true,
            unread: index !== 2, flagged: index === 0, senderName: entry[0], subject: entry[1],
            senderAddress: "avery@example.test", recipients: "hello@studio.test",
            accountName: entry[3], folderName: entry[4], receivedLabel: entry[2]
        }));
        window.view.selectProfile("account0");
        window.view.selectMessage("note0");
        return window;
    }

    function deliver(window, markup) {
        window.mail.reading = {messageId: "note0", state: "loaded", plainText: "Saved plain alternative", htmlText: markup};
    }

    function loaded(window) {
        const panel = findChild(window, "emailFormattedPanel");
        tryVerify(() => panel.item !== null && panel.item.ready && panel.height > 20, 10000);
        return panel.item;
    }

    function capture(window, tag) {
        if (!testListener.output())
            return;
        window.update();
        waitForRendering(window.view);
        wait(180);
        let done = false;
        window.captureRoot.grabToImage(result => {
            done = result.saveToFile(testListener.output() + "/" + tag + ".png");
        }, Qt.size(window.width, window.height));
        tryVerify(() => done);
    }

    function test_styles() {
        const window = openWindow();
        const markup = "<h1>See you in the print studio</h1>"
            + "<p>Hi Alex, your place in <strong>Winter landscapes</strong> is confirmed. We’ll make a two-color print from your favorite sketch.</p>"
            + "<table><thead><tr><th>Saturday, January 16</th><th>Studio 3</th></tr></thead>"
            + "<tbody><tr><td>10:00 am</td><td>Sketch and carve</td></tr>"
            + "<tr><td>11:30 am</td><td>Ink and print</td></tr></tbody></table>"
            + "<blockquote><strong>What to bring</strong><br>Pack a sketchbook and an apron. We’ll supply the ink, paper and carving tools.</blockquote>"
            + "<p>See you Saturday,<br><em>Avery</em></p>";
        deliver(window, markup);
        let previous = "";
        for (const style of ["fluid", "structured", "precise", "simple"]) {
            ShellTheme.previewMode = ["fluid", "precise"].includes(style) ? "dark" : "light";
            ShellTheme.appearanceProvider = {controlStyle: style, appearanceMode: ShellTheme.previewMode,
                appearanceAutomationSource: "desktop", scheduledAppearanceMode: ""};
            compare(ShellTheme.controlStyle, style);
            const web = loaded(window);
            verify(previous !== web.stylesheet);
            previous = web.stylesheet;
            verify(!findChild(window, "emailBody").visible);
            compare(findChild(window, "emailReaderSafetyLabel").text, "Formatted");
            capture(window, style);
        }
        window.width = 480;
        window.height = 620;
        window.view.selectMessage("note0");
        deliver(window, markup);
        loaded(window);
        capture(window, "compact");
        const viewport = findChild(window, "emailReaderScroll").contentItem;
        const web = loaded(window);
        tryVerify(() => viewport.contentHeight > viewport.height);
        mouseWheel(web, 40, 50, 0, -120);
        tryVerify(() => viewport.contentY > 0, 2000);
    }

    function test_protectionAndFallback() {
        const window = openWindow();
        const target = testListener.target();
        deliver(window, "<p>Test</p><script>document.title='Executed'</script><img src='" + target
            + "'><iframe src='" + target + "'></iframe><link rel='stylesheet' href='" + target + "'>");
        const web = loaded(window);
        tryVerify(() => web.renderProcessPid > 0);
        verify(web.renderProcessPid !== testListener.processId());
        verify(web.profile.offTheRecord && !web.settings.javascriptEnabled);
        verify(!web.settings.localStorageEnabled && !web.settings.autoLoadImages);
        verify(!web.settings.localContentCanAccessFileUrls && !web.settings.localContentCanAccessRemoteUrls);
        verify(!web.settings.navigateOnDropEnabled && web.title !== "Executed");
        verify(web.url.toString().startsWith("hyprshelld-mail:/"));
        const button = findChild(window, "emailFormatSwitch");
        button.click();
        const plain = findChild(window, "emailBody");
        tryVerify(() => plain.visible);
        compare(plain.text, "Saved plain alternative");
        compare(findChild(window, "emailFormattedPanel").item, null);
        button.click();
        const fresh = loaded(window);
        fresh.url = target;
        wait(250);
        compare(testListener.connections(), 0);
        fresh.failed = true;
        tryVerify(() => plain.visible);
        window.view.selectMessage("note1");
        compare(plain.text, "");
        tryCompare(findChild(window, "emailFormattedPanel"), "item", null);
        window.view.selectMessage("note0");
        deliver(window, "<script>no content</script>");
        tryVerify(() => findChild(window, "emailFormatStatus").text.includes("unavailable"));
        verify(plain.visible);
    }
}
