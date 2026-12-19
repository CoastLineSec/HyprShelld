pragma ComponentBehavior: Bound

import QtQuick
import QtTest
import "../../src/email" as EmailApp
import "../../src/email/EmailRecipients.js" as Recipients

TestCase {
    id: testCase
    name: "EmailRecipients"
    when: windowShown

    Component {
        id: harness
        Window {
            width: 340
            height: 280
            visible: true
            property alias field: field
            EmailApp.EmailRecipientField {
                id: field
                objectName: "recipient"
                x: 10
                y: 190
                width: 320
                caption: "To"
                readOnly: false
                text: ""
                warnings: []
                compact: true
                candidates: ["Amy <amy@example.test>", "Andy <andy@example.test>", "Ash <ash@example.test>",
                    "Ada <ada@example.test>", "Ally <ally@example.test>"]
            }
        }
    }

    function test_suggestionChipEditKeepsTailAndClipsToWindow() {
        const window = createTemporaryObject(harness, testCase);
        const field = window.field;
        const input = findChild(field, "recipientInput");
        field.text = "Amy <amy@example.test>, bob@example.test, unfinished@";
        field.edit(0);
        tryCompare(input, "activeFocus", true);
        input.text = "a";
        tryCompare(field, "suggestionsOpen", true);
        compare(field.suggestions.length, 5);
        const popup = findChild(field, "recipientSuggestions");
        tryCompare(popup, "opened", true);
        const bounds = popup.contentItem.mapToItem(window.contentItem, 0, 0);
        verify(bounds.y >= 0 && bounds.y + popup.contentItem.height < field.y);
        keyClick(Qt.Key_Up);
        compare(field.highlightedIndex, 4);
        tryVerify(() => {
            const row = findChild(window.contentItem, "recipientSuggestion-4");
            if (!row)
                return false;
            const top = row.mapToItem(popup.contentItem, 0, 0).y;
            return top >= 0 && top + row.height <= popup.contentItem.height;
        });
        keyClick(Qt.Key_Tab);
        compare(field.text, "Ally <ally@example.test>, bob@example.test, unfinished@");
        compare(field.editing, false);
        compare(input.text, "unfinished@");
        verify(!field.suggestionsOpen);
    }

    function test_suggestionDismissAndReplace() {
        const window = createTemporaryObject(harness, testCase);
        const field = window.field;
        const input = findChild(field, "recipientInput");
        const menu = findChild(field, "recipientSuggestions");
        input.forceActiveFocus();
        tryCompare(input, "activeFocus", true);
        input.text = "a";
        tryCompare(menu, "opened", true);
        keyClick(Qt.Key_Down);
        compare(field.highlightedIndex, 0);
        keyClick(Qt.Key_Escape);
        tryCompare(menu, "visible", false);
        compare(input.text, "a");
        keyClick(Qt.Key_N);
        tryCompare(menu, "opened", true);
        compare(field.highlightedIndex, -1);
        keyClick(Qt.Key_Down);
        field.candidates = ["Annie <annie@example.test>"];
        compare(field.highlightedIndex, -1);
        window.update();
        verify(waitForRendering(field));
        const row = findChild(window.contentItem, "recipientSuggestion-0");
        verify(row);
        mouseClick(row);
        compare(field.chipCount, 1);
        compare(field.text, "Annie <annie@example.test>");
        verify(input.activeFocus);
        verify(!field.suggestionsOpen);
    }

    function test_suggestionSelectionCannotExceedStorageLimit() {
        const window = createTemporaryObject(harness, testCase);
        const field = window.field;
        const input = findChild(field, "recipientInput");
        field.text = "a".repeat(4090) + ";";
        input.forceActiveFocus();
        tryCompare(input, "activeFocus", true);
        input.text = "am";
        const typed = field.text;
        tryCompare(field, "suggestionsOpen", true);
        tryCompare(findChild(field, "recipientSuggestions"), "opened", true);
        keyClick(Qt.Key_Down);
        compare(field.highlightedIndex, 0);
        keyClick(Qt.Key_Return);
        verify(!!field.entryError);
        compare(field.text, typed);
        compare(input.text, "am");
        compare(field.chipCount, 1);
    }

    function test_delimitersAndPartialInput() {
        const list = '  "Doe, Alex" <alex@example.test>, ;first@example.test\r\n'
            + 'second@example.test\t third@example.test\u2028fourth@example.test;  unfinished ';
        const partial = Recipients.segments(list);
        compare(partial.tokens, ['"Doe, Alex" <alex@example.test>', "first@example.test",
            "second@example.test", "third@example.test", "fourth@example.test"]);
        compare(partial.tail, "  unfinished ");
        compare(Recipients.split(list), partial.tokens.concat(["unfinished"]));
        compare(Recipients.split("\t, ; ;\n  "), []);
        compare(Recipients.segments("  In progress  ").tail, "  In progress  ");
        compare(Recipients.segments("a@example.test;").tail, "");
        compare(Recipients.split("one, <two,three>; four"), ["one", "<two,three>", "four"]);
        compare(Recipients.split('"Two\r\nlines" <one@example.test>'), ['"Two lines" <one@example.test>']);
    }

    function test_unfinishedGroupsRemainEditable() {
        for (const fragment of ['"Doe, Alex', 'Sam <partial@, another', '"Escaped \\"; still', '"ending\\']) {
            const result = Recipients.segments("first@example.test;" + fragment);
            compare(result.tokens, ["first@example.test"]);
            compare(result.tail, fragment);
            compare(Recipients.split(fragment), [fragment]);
            const item = Recipients.parse(fragment);
            verify(!item.valid);
            compare(item.label, fragment);
            compare(item.key, "");
        }
    }

    function test_displayNameAndDuplicateKey() {
        const named = '"Doe, \\"Jay\\"; Jr." <Jay+work@Lab.Example.test>';
        const bare = "jay+work@lab.example.test";
        compare(Recipients.split(named + "; " + bare), [named, bare]);
        const item = Recipients.parse("  " + named + " ");
        verify(item.valid);
        compare(item.raw, named);
        compare(item.address, "Jay+work@Lab.Example.test");
        compare(item.label, 'Doe, "Jay"; Jr.');
        compare(item.key, Recipients.parse(bare).key);
        verify(item.key !== Recipients.parse("jay@lab.example.test").key);
        compare(Recipients.parse('"old@example.test" <new@example.test>').label, "new@example.test");
        compare(Recipients.parse("Zoë Martin <z@example.test>").label, "Zoë Martin");
        compare(Recipients.parse("mél@example.test").key, Recipients.parse("me\u0301l@example.test").key);
    }

    function test_commonAddresses() {
        for (const text of ["<person@example.test>", "a.b+tag@my-site.example.test",
                "o'brien@example.test", '"two, words"@example.test', "王明 <王@例子.测试>",
                "user@xn--bcher-kva.test", "a".repeat(64) + "@example.test"]) {
            verify(Recipients.parse(text).valid, text);
        }
    }

    function test_invalidAddresses() {
        for (const text of ["", "a", "abc@", "abc@localhost", "@example.test", "a@@example.test",
                ".a@example.test", "a.@example.test", "a..b@example.test", "x@y..test", "x@y.",
                "a@.test", "a@-host.test", "a@host-.test", "x@bad_name.test", "a@site.123",
                "x y@example.test", "a@a .test", "a@site.test>", "A <b@example.test> text",
                "Bad <x@example.test> <y@example.test>", "a@example.test,b@example.test",
                "oops\n<test@example.test>", "a\u202eb@example.test", "mailto:a@example.test",
                "a".repeat(65) + "@example.test", "a@" + "b".repeat(64) + ".test"]) {
            const item = Recipients.parse(text);
            verify(!item.valid, text);
            compare(item.raw, text);
            compare(item.key, "");
        }
    }

    function test_suggestionsPreferPrefixesAndRecentMatches() {
        const rows = ["Ana Salas <ana@example.test>", "Amber Fox <alfa@example.test>",
            "Ali Brown <brown@example.test>", "Theo Pal <theo@example.test>",
            "alice@example.test", "Alex <avery@example.test>", "Alfie <alfie@example.test>"];
        compare(Recipients.suggestions(rows, "  AL ", []).map(row => row.raw),
            [rows[1], rows[2], rows[4], rows[5], rows[6]]);
        compare(Recipients.suggestions(rows.slice(0, 4), "al", []).map(row => row.raw),
            [rows[1], rows[2], rows[0], rows[3]]);
        compare(Recipients.suggestions(rows, " ", []), []);
        compare(Recipients.suggestions(rows, "unknown", []), []);
    }

    function test_largeContactSetAndIndependentRecentAliases() {
        const contacts = Array.from({length: 999}, (_, index) => "archive-" + index + "@example.test");
        const saved = "Anna <anna@example.test>";
        contacts.push(saved);
        const recent = ["Recent <ANNA@example.test>", "Anna <anna+personal@example.test>",
            "Ann <ann@example.test>", "Annika <annika@example.test>", "Joanne <joanne@example.test>",
            "Annie <annie@example.test>"];
        const matches = Recipients.suggestions(recent, "ann", ["ann@example.test"], contacts);
        compare(matches.map(row => row.raw), [saved, recent[1], recent[3], recent[5], recent[4]]);
        compare(matches.map(row => row.fromContacts), [true, false, false, false, false]);
        compare(Recipients.suggestions(recent, "ann", [])[0].raw, recent[0]);
    }

    function test_suggestionsUseOnlyValidUniqueMailboxes() {
        const rows = ['"Vega, Marta" <Marta@example.test>', "MARTA@EXAMPLE.TEST", "Marion <unfinished",
            "marie@example.test", "first@example.test, marilyn@example.test", "marco@example.test"];
        compare(Recipients.suggestions(rows, "mar", ["marie@example.test"]).map(row => row.raw),
            [rows[0], rows[5]]);
        compare(Recipients.suggestions(rows, "vega", ["marta@example.test"]), []);
        const names = ["Zoë <zoë@example.test>", "zoe\u0308@example.test"];
        compare(Recipients.suggestions(names, "ZOE\u0308", []).map(row => row.raw), [names[0]]);
    }

    function test_draftFieldBoundary() {
        const pasted = "a,".repeat(2047) + "x@";
        compare(pasted.length, 4096);
        compare(Recipients.split(pasted).join(","), pasted);
        const partial = '"' + "a;".repeat(2047) + "\\";
        compare(Recipients.segments(partial).tail, partial);
        verify(!Recipients.parse(partial).valid);
    }
}
