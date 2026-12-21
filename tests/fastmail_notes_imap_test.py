"""Exercise the standard-library IMAP parser without connecting to a provider."""

import io
import re
import secrets
import ssl
import unittest
from unittest.mock import patch

import fastmail_notes_imap as notes


MARKER = "HSN-5C129B47"
SUBJECT = f"Subject: {MARKER} rich\r\n\r\n".encode()
RAW = b"Content-Type: text/html\r\n" + SUBJECT + b"<b>Original</b>\r\n"


class Peer:
    """Only acknowledge the exact read-only commands used by the adapter."""

    folders = b'* LIST () "/" "MailNotes"\r\n* LIST (\\XNotes) "/" "Notes"\r\n'
    uids = [b"31 32 33"]
    capabilities = b"IMAP4rev1 CONDSTORE"
    size = len(RAW)
    raw = RAW
    fail_login = False
    wrong_uid = False
    flags = b"\\Seen \\Flagged $custom"
    subject = SUBJECT

    def __init__(self):
        self.pending = io.BytesIO(b"* OK test server\r\n")
        self.searches = 0
        self.fetched = []
        self.examined = []
        self.unexpected = False
        self.closed = False

    def makefile(self, mode):
        return self.pending

    def recv(self, size):
        return self.pending.read(size)

    def shutdown(self, how):
        pass

    def close(self):
        self.closed = True

    def sendall(self, line):
        tag, cmd = line.removesuffix(b"\r\n").split(b" ", 1)
        response = self.reply(cmd)
        self.pending.seek(0)
        self.pending.truncate()
        self.pending.write(response + tag + b" OK completed\r\n")
        self.pending.seek(0)

    def reply(self, cmd):
        if cmd == b"CAPABILITY":
            return b"* CAPABILITY " + self.capabilities + b"\r\n"
        if cmd.startswith(b"LOGIN "):
            if self.fail_login:
                raise OSError("private diagnostic")
            return b""
        if cmd == b'LIST "" "*Notes"':
            return self.folders
        if cmd in (b"EXAMINE Notes", b"EXAMINE INBOX.Notes"):
            self.examined.append(cmd)
            return b"* 4 EXISTS\r\n* OK [UIDVALIDITY 259] fixture\r\n"
        if cmd == b"UID SEARCH UNDELETED SUBJECT " + MARKER.encode():
            idx = min(self.searches, len(self.uids) - 1)
            self.searches += 1
            return b"* SEARCH " + self.uids[idx] + b"\r\n"
        if cmd == b"LOGOUT":
            return b"* BYE\r\n"
        match = re.fullmatch(rb"UID FETCH (\d+) \((.*)\)", cmd)
        if match:
            uid, fields = match.groups()
            if fields == b"UID RFC822.SIZE BODY.PEEK[HEADER.FIELDS (SUBJECT)]<0.16384>":
                subject = self.subject if uid != b"32" else b"Subject: Re: " + SUBJECT[9:]
                return (b"* 1 FETCH (UID %s RFC822.SIZE %d BODY[HEADER.FIELDS (SUBJECT)]<0> {%d}\r\n"
                        % (uid, self.size, len(subject)) + subject + b")\r\n")
            condstore = b"CONDSTORE" in self.capabilities
            prefix = b"UID FLAGS MODSEQ" if condstore else b"UID FLAGS"
            if fields == prefix + b" BODY.PEEK[]<0.%d>" % self.size:
                self.fetched.append(uid)
                return (b"* 1 FETCH (BODY[]<0> {%d}\r\n" % len(self.raw) + self.raw +
                        b" UID " + (b"99" if self.wrong_uid else uid) +
                        b" FLAGS (" + self.flags + b")" +
                        (b" MODSEQ (4242)" if condstore else b"") + b")\r\n")
        self.unexpected = True
        raise AssertionError("Unexpected command")


class CaptureTest(unittest.TestCase):
    def setUp(self):
        self.peer = Peer()

    def capture(self, marker=MARKER):
        def connect(client, timeout):
            self.assertEqual((client.host, client.port), ("imap.fastmail.com", 993))
            self.assertTrue(client.ssl_context.check_hostname)
            self.assertEqual(client.ssl_context.verify_mode, ssl.CERT_REQUIRED)
            self.assertTrue(0 < timeout <= 20)
            return self.peer

        with patch.object(notes._Reader, "_create_socket", connect):
            return notes.capture(secrets.token_hex(8), secrets.token_hex(12), marker)

    def tearDown(self):
        self.assertFalse(self.peer.unexpected)

    def test_exact_subject_duplicate_titles_and_wire_bytes(self):
        validity, records = self.capture()
        self.assertEqual(validity, 259)
        self.assertEqual(self.peer.examined, [b"EXAMINE Notes"])
        self.assertEqual(self.peer.fetched, [b"31", b"33"])
        self.assertEqual(self.peer.searches, 2)
        self.assertEqual([r.uid for r in records], [31, 33])
        for record in records:
            self.assertEqual(record.raw, RAW)
            self.assertEqual(record.modseq, 4242)
            self.assertEqual(record.flags, ("\\Seen", "\\Flagged", "$custom"))
            self.assertNotIn("Original", repr(record))
        self.assertTrue(self.peer.closed)

    def test_inbox_namespace_without_condstore(self):
        self.peer.folders = b'* LIST () "." INBOX.Notes\r\n'
        self.peer.capabilities = b"IMAP4rev1"
        _, records = self.capture()
        self.assertIsNone(records[0].modseq)
        self.assertEqual(self.peer.examined, [b"EXAMINE INBOX.Notes"])

    def test_only_exact_sample_titles_permit_body_reads(self):
        for suffix in ("", " rich private", " unrelated", " rich\r\nSubject: extra"):
            self.peer = Peer()
            self.peer.subject = f"Subject: {MARKER}{suffix}\r\n\r\n".encode()
            self.assertEqual(self.capture(), (259, []))
            self.assertFalse(self.peer.fetched)
        self.peer = Peer()
        self.peer.subject = f"Subject: =?utf-8?Q?{MARKER}_rich?=\r\n\r\n".encode()
        self.assertEqual(len(self.capture()[1]), 2)

    def test_reject_deleted_or_replaced_sample(self):
        self.peer.flags = b"\\Seen \\DeLeTeD"
        with self.assertRaises(notes.CaptureError):
            self.capture()
        self.peer = Peer()
        self.peer.subject = SUBJECT.replace(b"rich", b"edits")
        with self.assertRaises(notes.CaptureError):
            self.capture()

    def test_empty_collection(self):
        self.peer.uids = [b""]
        self.assertEqual(self.capture(), (259, []))

    def test_ambiguous_or_unrelated_paths(self):
        for rows in (b'* LIST () "/" "MailNotes"\r\n', Peer.folders + b'* LIST () "/" INBOX/Notes\r\n'):
            self.peer = Peer()
            self.peer.folders = rows
            with self.assertRaises(notes.CaptureError):
                self.capture()
            self.assertFalse(self.peer.examined)

    def test_reject_excess_or_invalid_ids(self):
        for uids in (b"31 31", b"0", b"4294967296", b"1:*", b" ".join(str(i).encode() for i in range(1, 18))):
            self.peer = Peer()
            self.peer.uids = [uids]
            with self.assertRaises(notes.CaptureError):
                self.capture()
            self.assertFalse(self.peer.fetched)

    def test_changed_inventory_or_wrong_uid(self):
        self.peer.uids = [b"31", b"31 33"]
        with self.assertRaises(notes.CaptureError):
            self.capture()
        self.peer = Peer()
        self.peer.wrong_uid = True
        with self.assertRaises(notes.CaptureError):
            self.capture()

    def test_refuse_size_overruns_and_truncation(self):
        self.peer.size = notes.MAX_RECORD + 1
        with self.assertRaises(notes.CaptureError):
            self.capture()
        self.assertFalse(self.peer.fetched)
        for raw in (RAW[:-1], RAW + b"x", RAW.replace(MARKER.encode(), b"X" * len(MARKER))):
            self.peer = Peer()
            self.peer.raw = raw
            with self.assertRaises(notes.CaptureError):
                self.capture()

    def test_invalid_marker_and_redacted_failure(self):
        with self.assertRaises(notes.CaptureError):
            self.capture(MARKER + "\r\n")
        self.assertFalse(self.peer.closed)
        self.peer.fail_login = True
        with self.assertRaises(notes.CaptureError) as error:
            self.capture()
        self.assertNotIn("private diagnostic", str(error.exception))
        self.assertTrue(self.peer.closed)


if __name__ == "__main__":
    unittest.main()
