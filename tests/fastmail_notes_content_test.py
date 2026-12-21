"""Synthetic Apple-style MIME. These tests make no Fastmail requests."""

import base64
import io
import json
import subprocess
import unittest
from email import policy
from email.message import EmailMessage
from unittest.mock import patch

from fastmail_notes_imap import Record
from fastmail_notes_live import compare, describe, inspect_record, main, prompt

MARKER = "HSN-5C129B47"
PIXEL = base64.b64decode(
    "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNk+A8AAQUA"
    "AScY42YAAAAASUVORK5CYII=")


def note(title, text, *, uid=11, identity="unique", flags=(), picture=None):
    msg = EmailMessage(policy=policy.SMTP)
    msg["Subject"] = MARKER + " " + title
    msg["X-Uniform-Type-Identifier"] = "com.apple.mail-note"
    msg["X-Universally-Unique-Identifier"] = identity
    msg["X-Mail-Created-Date"] = "Mon, 14 Dec 2026 10:00:00 +0000"
    msg.set_content(text, subtype="html", charset="utf-8", cte="quoted-printable")
    if picture is not None:
        msg.add_related(picture, maintype="image", subtype="png", cid="<picture@local>",
                        filename="private.png", disposition="inline")
        msg.set_boundary("test-boundary")
    return Record(uid, tuple(flags), msg.as_bytes())


class ContentTest(unittest.TestCase):
    def observe(self, *records):
        return describe(records, MARKER)

    def test_rich_text_and_unicode_without_rendering(self):
        for body in ('Cafe\u0301 <b>bold</b> <i>italic</i>',
                     'Café <strong>bold</strong> <em>italic</em>',
                     'Café <span style="font-weight: 700; font-style:italic">bold italic</span>'):
            original = note("rich", body)
            copy = bytes(bytearray(original.raw))
            parsed = inspect_record(original, MARKER)
            self.assertTrue(all(parsed.evidence[name] for name in
                                ("html", "bold", "italic", "note_header", "has_identity")))
            self.assertEqual(parsed.evidence["samples"], ["Café"])
            self.assertEqual(original.raw, copy)
            plain = self.observe(note("rich", "Café bold italic"))
            self.assertFalse(compare([parsed], plain, True)[0]["matches"][0]["parts_retained"])

    def test_both_image_references_and_original_bytes(self):
        for markup in ('<object type="application/x-apple-msg-attachment" '
                       'data="cid:picture%40local"></object>', '<img src="cid:picture@local">'):
            before = self.observe(note("image", "Picture " + markup, picture=PIXEL))
            self.assertEqual(before[0].evidence["linked_images"], 1)
            self.assertEqual(before[0].evidence["unresolved_cids"], 0)
            for data, retained in ((PIXEL, True), (PIXEL[:-2], False), (None, False)):
                after = self.observe(note("image", "Changed " + markup, picture=data, uid=12))
                change = compare(before, after, True)[0]["matches"][0]
                self.assertEqual(change["images_retained"], retained)
                self.assertEqual(after[0].evidence["unresolved_cids"], int(data is None))
                self.assertFalse(change["parts_retained"])

    def test_duplicates_cannot_mask_a_lost_picture(self):
        baseline = self.observe(note("image", "Picture", picture=PIXEL))
        after = self.observe(note("image", "Picture"),
                             note("image", "Picture", identity="copy", uid=12, picture=PIXEL))
        actual, duplicate = compare(baseline, after, True)[0]["matches"]
        self.assertTrue(actual["identity_retained"])
        self.assertFalse(actual["images_retained"])
        self.assertFalse(duplicate["identity_retained"])
        self.assertTrue(duplicate["images_retained"])

    def test_do_not_merge_alternatives_attachments_or_markup(self):
        msg = EmailMessage(policy=policy.SMTP)
        msg["Subject"] = MARKER + " edits"
        msg.set_content("Original Phone edit")
        msg.add_alternative("<head><title>Phone edit</title></head>"
                            "<style>Phone edit</style><script>Phone edit</script>"
                            "<b>Unrelated title</b>Original Web edit", subtype="html")
        msg.add_attachment("Phone edit", filename="other.txt")
        result = self.observe(Record(1, (), msg.as_bytes()))[0].evidence
        self.assertEqual(result["samples"], ["Original", "Web edit"])
        self.assertFalse(result["bold"])

    def test_no_external_content_or_private_output(self):
        record = note("image", 'Private body<img src="https://invalid.example/private">',
                      identity="private-uuid", picture=PIXEL, flags=("$private",))
        with patch("socket.socket", side_effect=AssertionError("network access")):
            before = self.observe(record)
            self.assertEqual(before[0].evidence["linked_images"], 0)
            report = json.dumps([before[0].evidence, compare(before, before, True)])
        self.assertNotIn("private", report.lower())
        self.assertNotIn("invalid.example", report)
        self.assertNotIn("iVBOR", report)

    def test_flag_change_does_not_prove_a_pin_or_modify_the_note(self):
        baseline = self.observe(note("rich", "Café", flags=("\\Seen", "\\Recent")))
        after = self.observe(note("rich", "Café", flags=("\\Seen", "\\Flagged")))
        self.assertTrue(after[0].evidence["flagged"])
        self.assertNotIn("pinned", after[0].evidence)
        result = compare(baseline, after, True)[0]["matches"][0]
        self.assertTrue(result["flags_changed"])
        self.assertTrue(result["wire_retained"])
        self.assertTrue(result["parts_retained"])
        self.assertTrue(result["uid_retained"])

    def test_concurrent_versions_and_disappearance(self):
        base = note("edits", "Original")
        before = self.observe(base)
        phone = note("edits", "Original Phone edit", uid=12)
        web = note("edits", "Original Web edit", uid=13)
        fork = self.observe(phone, web)
        self.assertEqual([o.evidence["samples"] for o in fork],
                         [["Original", "Phone edit"], ["Original", "Web edit"]])
        report = compare(before, fork, True)[0]["matches"]
        self.assertEqual([m["index"] for m in report], [0, 1])
        self.assertFalse(any(m["wire_retained"] for m in report))
        copies = compare(before, self.observe(base, phone, web), True)[0]["matches"]
        self.assertEqual([m["wire_retained"] for m in copies], [True, False, False])
        self.assertIsNone(compare(before, before, False)[0]["matches"][0]["uid_retained"])
        gone = compare(before, [], True)[0]
        self.assertEqual(gone["matches"], [])
        self.assertNotIn("deleted", gone)
        merged = self.observe(note("edits", "Original Phone edit Web edit", uid=14))
        self.assertEqual(merged[0].evidence["samples"], ["Original", "Phone edit", "Web edit"])

    def test_wait_for_complete_baseline(self):
        first = self.observe(note("edits", "Original"))
        full = first + self.observe(note("rich", "Café"), note("image", "Picture"))
        with (patch("sys.argv", ["observer", "--marker", MARKER]),
              patch.dict("os.environ", {"WAYLAND_DISPLAY": "test"}),
              patch("fastmail_notes_live.resource.setrlimit"),
              patch("fastmail_notes_live.prompt", return_value=("", "")),
              patch("fastmail_notes_live.snapshot", side_effect=[(1, v) for v in (first, full, [], full)]),
              patch("fastmail_notes_live.dialog", side_effect=[None, None, None, SystemExit(0)]),
              patch("sys.stdout", new_callable=io.StringIO) as output,
              self.assertRaises(SystemExit)):
            main()
        steps = [json.loads(line) for line in output.getvalue().splitlines()]
        self.assertNotIn("since_start", steps[1])
        self.assertEqual(len(steps[2]["since_start"]), 3)
        self.assertEqual(steps[3]["since_previous"], [])
        self.assertEqual(len(steps[3]["since_start"]), 3)

    def test_reject_other_titles_and_require_explicit_opt_in(self):
        self.assertFalse(self.observe(note("rich extra", "private")))
        with patch("sys.argv", ["fastmail_notes_live.py"]), patch("fastmail_notes_live.prompt") as login:
            self.assertEqual(main(), 77)
            login.assert_not_called()

    def test_prompt_cancellation_and_empty_fields_do_not_start_capture(self):
        for code, fields in ((1, b""), (0, b"user@example.invalid|\n"), (0, b"|invalid\n")):
            with (patch("sys.argv", ["observer", "--marker", MARKER]),
                  patch.dict("os.environ", {"WAYLAND_DISPLAY": "test"}),
                  patch("fastmail_notes_live.resource.setrlimit"),
                  patch("fastmail_notes_live.subprocess.run",
                        return_value=subprocess.CompletedProcess([], code, fields)),
                  patch("fastmail_notes_live.snapshot") as snapshot,
                  self.assertRaises(SystemExit) as exit_status):
                main()
            snapshot.assert_not_called()
            self.assertNotIn("invalid", str(exit_status.exception))

    def test_dialog_uses_masked_input_and_keeps_login_out_of_arguments(self):
        fields = b"user@example.invalid|fake test only\n"
        with patch("fastmail_notes_live.subprocess.run",
                   return_value=subprocess.CompletedProcess([], 0, fields)) as run:
            self.assertEqual(prompt(MARKER), ("user@example.invalid", "faketestonly"))
        args = run.call_args.args[0]
        self.assertIn("--add-password=Mail app password", args)
        self.assertNotIn("user@example.invalid", str(args))
        self.assertNotIn("fake test only", str(args))
        self.assertEqual(run.call_args.kwargs["stdout"], subprocess.PIPE)


if __name__ == "__main__":
    unittest.main()
