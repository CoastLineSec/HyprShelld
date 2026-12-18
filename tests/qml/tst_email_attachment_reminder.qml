pragma ComponentBehavior: Bound

import QtQuick
import QtTest
import "../../src/email/EmailAttachmentReminder.js" as Reminder

TestCase {
    name: "EmailAttachmentReminder"

    function test_ownWords() {
        for (const line of [
            "Please find attached the invoice.", "See the attachment.",
            "I’ve attached our proposal.", "I've just attached two PDFs.",
            "We have attached a photo.", "I'm attaching my notes.",
            "Attached are the signed forms.", "ATTACHED: the schedule",
            "Please review the attached report.", "The report is attached.",
            "See\t  the  attachments!", "Please find enclosed a copy.",
            "I included it as an attachment.", "The invoice is attached to this email.",
            "Here’s the attachment.", "Here are the attachments.", "I've included an attachment.",
            "The contract has been attached.", "No files yesterday. I've attached them today."
        ])
            verify(Reminder.mentioned("", line, null), line);
        verify(Reminder.mentioned("Invoice attached", "", null));
        verify(Reminder.mentioned("Attached report", "Best wishes", null));
        verify(Reminder.mentioned("Re: Report", "See attached.", null));
    }

    function test_unrelatedText() {
        for (const line of [
            "", "Please attach your notes.", "I'll attach it tomorrow.", "The attachment limit is 25 MB.",
            "No files are attached.", "The invoice isn't attached.", "I haven’t attached anything.",
            "The documents are not attached.", "I’ve attached nothing.", "Nothing is attached.",
            "We can't open the attachment.", "Can you send it without attachments?",
            "I am attached to this place.", "The child is attached to the toy.", "No strings attached.",
            "See the attachment in my previous email.", "Check the attachments from the original message.",
            "I study attachment theory.", "I opened a reattached file.",
            "Please see attached@example.test", "See https://example.test/attached",
            "See www.example.test/attachments", "See mailto:attached@example.test"
        ])
            verify(!Reminder.mentioned("", line, null), line);
    }

    function test_history() {
        for (const subject of ["Re: Invoice attached", " FWD: Attached report", "fw: Re: See attached files"])
            verify(!Reminder.mentioned(subject, "Received.", null));
        for (const body of [
            "Thanks!\n On Saturday, Robin wrote:\n> See attached.\n  >> Please see the attachments.",
            "Thanks!\r\nRobin wrote:\r\nPlease see the attached file.",
            "Thanks!\nOriginal message\n> I am attaching my notes.",
            "---------- Forwarded message ----------\nFrom: Robin\nSubject: Invoice attached\nSee attached.",
            "FYI\n-----Original Message-----\nI've attached the report.",
            "FYI\nBegin forwarded message:\nSee attached.",
            "FYI\nFrom: Robin\nSent: Thursday\nSubject: Attached report\nThe report is attached.",
            "   > Attached please find the forms.\nThanks!"
        ])
            verify(!Reminder.mentioned("", body, null), body);
        verify(Reminder.mentioned("", "Robin wrote:\n> Did you finish?\nI've attached the report.\n> Thanks!", null));
        verify(Reminder.mentioned("", "See attached!\n---------- Forwarded message ----------\nHello", null));
    }

    function test_signatures() {
        const intro = "Hello 🌿";
        const block = "\n\n-- \nAlex\nPlease see attached.";
        const quote = "\n\nRobin wrote:\n> I've attached the proposal.";
        const marker = {start: intro.length, length: block.length, quote: intro.length};
        verify(!Reminder.mentioned("", intro + block + quote, marker));
        verify(Reminder.mentioned("", intro + block + quote + "\nI've attached my edits.", marker));
        verify(!Reminder.mentioned("", intro + quote + block, Object.assign({}, marker, {start: intro.length + quote.length})));
        verify(!Reminder.mentioned("", "Thanks\r\n-- \r\nSee the attachment.", null));
        verify(!Reminder.mentioned("", "Thanks\n--\nInvoice attached", null));
        verify(Reminder.mentioned("", "I've attached it.\n-- \nAlex", null));
        verify(Reminder.mentioned("", "I've attached it.", {start: 0, length: 17, quote: -1}));
    }

    function test_largeDraft() {
        const tail = " See the attached file.";
        verify(Reminder.mentioned("", "a".repeat(1024 * 1024 - tail.length) + tail, null));
        verify(!Reminder.mentioned("", "\n".repeat(1000000) + "> See the attached file.", null));
    }
}
