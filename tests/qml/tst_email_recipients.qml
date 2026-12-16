import QtQuick
import QtTest
import "../../src/email/EmailRecipients.js" as Recipients

TestCase {
    name: "EmailRecipients"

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

    function test_draftFieldBoundary() {
        const pasted = "a,".repeat(2047) + "x@";
        compare(pasted.length, 4096);
        compare(Recipients.split(pasted).join(","), pasted);
        const partial = '"' + "a;".repeat(2047) + "\\";
        compare(Recipients.segments(partial).tail, partial);
        verify(!Recipients.parse(partial).valid);
    }
}
