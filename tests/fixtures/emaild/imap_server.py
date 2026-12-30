#!/usr/bin/env python3
"""Deterministic loopback IMAP qualification server for Emaild's Camel adapter.

Only the bounded grammar exercised by the adapter is implemented. Accepted
commands are recorded by safe command class, never by credential or mailbox
argument. Metadata access requires a narrow allowlist of header fields.
Only the reader modes permit bounded PEEK of known MIME parts.
Only Sent modes permit APPEND, after an empty Message-ID SEARCH.
Flag modes allow one explicit, bounded UID STORE followed by verification.
Move modes allow only UID MOVE between existing fixture folders.
All other mutations, full message requests and command floods are rejected.
"""

from __future__ import annotations

import argparse
import base64
import hashlib
import re
import signal
import socket
import ssl
import subprocess
import sys
import tempfile
import threading
import time
from dataclasses import dataclass, replace
from email.parser import BytesHeaderParser
from pathlib import Path


EXPECTED_LOGIN = "person@example.test"
EXPECTED_PASSWORD = "synthetic-emaild-password"
MAXIMUM_FETCH_WINDOW = 200
HEADER_FIELDS = "DATE FROM REPLY-TO TO CC SUBJECT MESSAGE-ID REFERENCES IN-REPLY-TO"

COMMAND_LIMITS = {
    "CONNECT": 4,
    "TLS": 4,
    "CAPABILITY": 8,
    "STARTTLS": 4,
    "AUTH": 1,
    "NAMESPACE": 4,
    "LIST": 8,
    "LSUB": 8,
    "STATUS": 32,
    "SELECT": 4,
    "PAGE_SEARCH": 4,
    "FLAG_REFRESH": 1,
    "UID_FETCH": 4,
    "STRUCTURE": 1,
    "PEEK": 2,
    "NOOP": 4,
    "LOGOUT": 4,
}


@dataclass(frozen=True)
class Message:
    uid: int
    flags: tuple[str, ...]
    internal_date: str
    date_header: str
    subject: str
    sender_name: str
    sender_mailbox: str
    sender_host: str
    recipient_name: str
    recipient_mailbox: str
    recipient_host: str
    message_id: str
    size: int
    projected: bytes | None = None


@dataclass(frozen=True)
class Mailbox:
    name: str
    attributes: tuple[str, ...]
    subscribed: bool
    uid_validity: int
    uid_next: int
    highest_mod_sequence: int
    messages: tuple[Message, ...]

    @property
    def unseen(self) -> int:
        return sum("\\Seen" not in message.flags for message in self.messages)


MESSAGES = (
    Message(3, ("\\Seen",), "20-Sep-2025 09:15:00 -0400",
            "Sat, 20 Sep 2025 09:15:00 -0400", "Welcome to Emaild", "Avery",
            "avery", "example.test", "Person", "person", "example.test",
            "<welcome-3@example.test>", 731),
    Message(7, ("\\Seen", "\\Answered"), "21-Sep-2025 10:30:00 -0400",
            "Sun, 21 Sep 2025 10:30:00 -0400", "Design notes", "Morgan",
            "morgan", "example.test", "Person", "person", "example.test",
            "<design-7@example.test>", 912),
    Message(11, ("\\Seen", "$project"), "22-Sep-2025 11:45:00 -0400",
            "Mon, 22 Sep 2025 11:45:00 -0400", "Calendar handoff", "Jordan",
            "jordan", "example.test", "Person", "person", "example.test",
            "<calendar-11@example.test>", 1081),
    Message(14, ("\\Flagged",), "23-Sep-2025 12:00:00 -0400",
            "Tue, 23 Sep 2025 12:00:00 -0400", "Release review", "Riley",
            "riley", "example.test", "Person", "person", "example.test",
            "<review-14@example.test>", 1250),
    Message(15, (), "24-Sep-2025 13:05:00 -0400",
            "Wed, 24 Sep 2025 13:00:00 -0400", "Newest bounded message",
            "Casey", "casey", "example.test", "Person", "person",
            "example.test", "<newest-15@example.test>", 1440),
)


def mailboxes(uid_validity: int) -> tuple[Mailbox, ...]:
    return (
        Mailbox("INBOX", ("\\Inbox", "\\HasNoChildren"), True,
                uid_validity, 16, 25, MESSAGES),
        Mailbox("Sent", ("\\Sent", "\\HasNoChildren"), True,
                uid_validity + 1, 3, 4,
                (Message(2, ("\\Seen",), "19-Sep-2025 08:00:00 -0400",
                         "Fri, 19 Sep 2025 08:00:00 -0400", "Sent sample",
                         "Person", "person", "example.test", "Avery", "avery",
                         "example.test", "<sent-2@example.test>", 620),)),
        Mailbox("Drafts", ("\\Drafts", "\\HasNoChildren"), True,
                uid_validity + 2, 2, 2, ()),
        Mailbox("Archive", ("\\Archive", "\\HasNoChildren"), False,
                uid_validity + 3, 1, 1, ()),
        Mailbox("Junk", ("\\Junk", "\\HasNoChildren"), True,
                uid_validity + 4, 1, 1, ()),
        Mailbox("Trash", ("\\Trash", "\\HasNoChildren"), True,
                uid_validity + 5, 1, 1, ()),
        Mailbox("Projects", ("\\Noselect", "\\HasChildren"), True,
                0, 0, 0, ()),
        Mailbox("Projects/Alpha", ("\\HasNoChildren",), True,
                uid_validity + 6, 5, 7, ()),
    )


class SentMailbox:
    """Synthetic store persists across separate Camel connections."""
    def __init__(self, mode: str, auto_file: Path | None) -> None:
        self.auto_file = auto_file
        self.mailbox = replace(mailboxes(777)[1], uid_next=2001)
        if mode == "sent-no-role":
            self.mailbox = replace(self.mailbox, attributes=("\\HasNoChildren",))
        sample = self.mailbox.messages[0]
        if mode == "sent-wrong-sender":
            sample = replace(sample, sender_mailbox="other")
        elif mode == "sent-empty-headers":
            sample = replace(sample, projected=b"\r\n")
        elif mode == "sent-draft":
            sample = replace(sample, flags=("\\Draft",))
        self.mailbox = replace(self.mailbox, messages=(sample,))

    def save(self, raw: bytes, expected_id: str | None = None) -> bool:
        if not raw.endswith(b"\r\n") or b"\r\n\r\n" not in raw:
            return False
        headers = BytesHeaderParser().parsebytes(raw.split(b"\r\n\r\n", 1)[0])
        message_id = headers.get("Message-ID")
        if (not message_id or headers.get_all("From") != [EXPECTED_LOGIN] or
                "Bcc" in headers or "Resent-Bcc" in headers or
                (expected_id and message_id != expected_id)):
            return False
        if any(item.message_id == message_id for item in self.mailbox.messages):
            return not expected_id
        fields = HEADER_FIELDS.lower().split()
        projected = "".join(f"{key}: {value}\r\n" for key, value in headers.raw_items()
                            if key.lower() in fields) + "\r\n"
        message = replace(self.mailbox.messages[0], uid=self.mailbox.uid_next,
                          message_id=message_id, projected=projected.encode("ascii"),
                          size=len(raw))
        self.mailbox = replace(self.mailbox, uid_next=message.uid + 1,
                               messages=(*self.mailbox.messages, message))
        return True


class Audit:
    def __init__(self) -> None:
        self.counts: dict[str, int] = {}
        self.inbox = MESSAGES
        self.folders = mailboxes(777)
        self.lock = threading.Lock()

    def record(self, event: str, detail: str = "") -> bool:
        with self.lock:
            count = self.counts.get(event, 0) + 1
            self.counts[event] = count
            if count > COMMAND_LIMITS.get(event, 0):
                print(f"VIOLATION imap LIMIT-{event}", file=sys.stderr,
                      flush=True)
                return False
            suffix = f" {detail}" if detail else ""
            print(f"AUDIT imap {event}{suffix}", file=sys.stderr, flush=True)
            return True

    def unsupported(self, command: str) -> None:
        safe = command if command.replace("-", "").replace("_", "").isalnum() else "INVALID"
        print(f"VIOLATION imap UNSUPPORTED-{safe}", file=sys.stderr,
              flush=True)


def send_line(stream, value: str) -> None:
    stream.write(value.encode("ascii") + b"\r\n")
    stream.flush()


def read_line(stream) -> str | None:
    value = stream.readline(32769)
    if not value or len(value) > 32768:
        return None
    try:
        return value.rstrip(b"\r\n").decode("ascii")
    except UnicodeDecodeError:
        return None


def quote(value: str) -> str:
    return '"' + value.replace("\\", "\\\\").replace('"', '\\"') + '"'


def parse_mailbox(value: str) -> str | None:
    value = value.strip()
    if value.startswith('"'):
        match = re.match(r'^"((?:[^"\\]|\\.)*)"', value)
        if not match:
            return None
        return match.group(1).replace('\\"', '"').replace('\\\\', '\\')
    match = re.match(r'^([^ ()]+)', value)
    return match.group(1) if match else None


def plain_credential(value: str) -> tuple[str, str] | None:
    try:
        decoded = base64.b64decode(value, validate=True)
        parts = decoded.split(b"\0")
        if len(parts) != 3:
            return None
        return parts[1].decode("utf-8"), parts[2].decode("utf-8")
    except (ValueError, UnicodeDecodeError):
        return None


def capabilities(tls_active: bool, starttls: bool, fallback: bool, mode: str) -> str:
    if not tls_active:
        return "IMAP4rev1 STARTTLS LOGINDISABLED" if starttls else "IMAP4rev1 LOGINDISABLED"
    base = "IMAP4rev1 AUTH=PLAIN AUTH=LOGIN NAMESPACE"
    if mode == "sent-literal-plus":
        base += " LITERAL+"
    if mode.startswith("move"):
        if mode != "move-disabled":
            base += " MOVE"
        if mode != "move-no-uidplus":
            base += " UIDPLUS"
    if fallback:
        return base
    return base + " LIST-EXTENDED LIST-STATUS SPECIAL-USE CONDSTORE"


def status_line(mailbox: Mailbox, include_modseq: bool) -> str:
    fields = (f"MESSAGES {len(mailbox.messages)} UNSEEN {mailbox.unseen} "
              f"UIDVALIDITY {mailbox.uid_validity} UIDNEXT {mailbox.uid_next}")
    if include_modseq:
        fields += f" HIGHESTMODSEQ {mailbox.highest_mod_sequence}"
    return f"* STATUS {quote(mailbox.name)} ({fields})"


def header_bytes(message: Message) -> bytes:
    # Include an unrequested Bcc to verify the client projects only allowed
    # fields, even if a server incorrectly includes extra headers.
    reply = (
        "Reply-To: =?UTF-8?Q?Smith=2C_Jo?= <jo@example.test>,\r\n"
        "\tHelp <help@example.test>\r\n"
        'Cc: "Lee, Ash" <ash@example.test>\r\n'
        "Bcc: private@example.test\r\n"
        "References: <welcome-3@example.test>\r\n"
        "\t<review-14@example.test>\r\n"
        "In-Reply-To: <review-14@example.test>\r\n"
    ) if message.uid == 15 else ""
    headers = (
        f"Date: {message.date_header}\r\n"
        f"From: {message.sender_name} <{message.sender_mailbox}@{message.sender_host}>\r\n"
        f"To: {message.recipient_name} <{message.recipient_mailbox}@{message.recipient_host}>\r\n"
        f"{reply}"
        f"Subject: {message.subject}\r\n"
        f"Message-ID: {message.message_id}\r\n"
        "\r\n"
    )
    return headers.encode("ascii")


def send_fetch(stream, sequence: int, message: Message, mode: str) -> None:
    headers = message.projected or header_bytes(message)
    if mode == "header-oversized" and message.uid == 15:
        headers = b"Reply-To: " + b"A" * (96 * 1024) + b"\r\n\r\n"
    flags = " ".join(message.flags)
    if mode == "header-atoms":
        flags = r"\Seen +1 [Junk] a[b c]d a+b c++ \Flagged"
    if mode == "header-8bit":
        headers = (b"From: S\xe9 <s@example.test>\r\n"
                   b"Reply-To: J\xf6 <j@example.test>\r\n"
                   b"To: T\xe9 <t@example.test>, bad\xe9@example.test, jos\xc3\xa9@example.test\r\n"
                   b"Cc: C\xff <c@example.test>\r\n\r\n")
        if message.uid == 7:
            headers = b"Reply-To: bad\xe9@example.test\r\n\r\n"
        if message.uid == 11:
            headers = b'To: "\xa5\\" <t@example.test>, c@example.test\r\n\r\n'
    if mode == "header-comments":
        # A final 0x5c in a legacy encoding may look like a quoted-pair.
        headers = b"From: s@example.test (\xb3\\)\r\n" + {
            3: (b"To: t@example.test (\xb3\\), u@example.test, v@example.test\r\n"
                b"Cc: c@example.test (\x83\\), d@example.test, e@example.test\r\n"
                b"Reply-To: r@example.test (\xb3\\), z@example.test\r\n"),
            7: (b"To: t@example.test (outer (\xb3\\)), u@example.test\r\n"
                b"Cc: Name (\xb3\\) <c@example.test>, d@example.test\r\n"
                b"Reply-To: r@example.test (\xb3\\(inner)), z@example.test\r\n"),
            11: (b'To: "\xb3\\(Sales)" <t@example.test>, u@example.test\r\n'
                 b"Cc: Name\xb3\\(Sales) <c@example.test>, d@example.test\r\n"
                 b"Reply-To: r@example.test (a\\)b), z@example.test\r\n"),
            14: (b"To: t@example.test (\xb3\\)\r\n"
                 b"Cc: c@example.test, d@example.test (\xb3\\)\r\n"
                 b"Reply-To: r@example.test (\xb3\\)\r\n"),
            15: (b"To: t@example.test (\xb3\\middle), u@example.test\r\n"
                 b"Cc: c@example.test (\xe9), d@example.test\r\n"
                 b"Reply-To: r@example.test (\xb3\\\\), z@example.test\r\n"),
        }[message.uid] + b"\r\n"
    if mode in ("header-unusual", "flags-unusual"):
        if message.uid == 3:
            flags += r" work Work \Important " + "z" * 260
            headers = b"Subject: broken\0text\r\nFrom: root@example.test\r\nReply-To: bad\0text\r\n\r\n"
        if message.uid == 7:
            flags += " " + " ".join("k" + str(i) for i in range(64)) + " $NotJunk"
            headers = (b"From: sender@example.test\r\nSubject: " + b"a" * 8191 +
                       "\U0001f333".encode() + b"b" * 1000 + b"\r\n" +
                       b"To: " + b", ".join(b"user" + str(i).encode() + b"@example.test"
                                            for i in range(300)) + b"\r\n\r\n")
        if message.uid == 11:
            flags = " ".join("flag" + str(i) for i in range(8400)) + r" \Seen \Flagged"
            headers = (b"References: <a@example.test>\r\n" * 280 +
                       b"From: sender@example.test\r\nSubject: Many fields\r\n\r\n")
        if message.uid == 14:
            headers = (b"To: " + b", ".join(b"long_recipient_number" + str(i).encode()
                       + b"@example.test" for i in range(3000)) +
                       b"\r\nFrom: sender@example.test\r\nSubject: After large field\r\n\r\n")
    prefix = (f"* {sequence} FETCH (FLAGS ({flags}) "
              f"RFC822.SIZE {message.size} INTERNALDATE {quote(message.internal_date)} "
              f"BODY[HEADER.FIELDS ({HEADER_FIELDS})] {{{len(headers)}}}\r\n")
    stream.write(prefix.encode("ascii"))
    stream.write(headers)
    stream.write(f" UID {message.uid})\r\n".encode("ascii"))
    stream.flush()


def file_parts(mode: str) -> tuple[str, dict[str, bytes]]:
    data = base64.b64encode(bytes(range(256)) * 768) + b"\r\n"
    if mode == "body-files-limit":
        data = base64.b64encode(b"x" * (10 * 1024 * 1024 + 1))
    elif mode == "body-files-invalid":
        data = b"!!!!"
    quoted = b"A=ZZ" if mode == "body-files-bad-escape" else b"ABC=00=\r\n=FF\r\n"
    first = ('("APPLICATION" "OCTET-STREAM" NIL NIL NIL '
             f'"BASE64" {len(data)} NIL ("ATTACHMENT" '
             '("FILENAME*0*" "utf-8\'\'Caf%C3%A9" "FILENAME*1" ".bin")))')
    second = ('("APPLICATION" "OCTET-STREAM" ("NAME" "=?UTF-8?B?Q2Fmw6kuYmlu?=") '
              f'NIL NIL "QUOTED-PRINTABLE" {len(quoted)} NIL NIL)')
    empty = '("IMAGE" "PNG" ("NAME" "../secret") NIL NIL "BINARY" 0)'
    large = '("IMAGE" "PNG" ("NAME" "big.png") NIL NIL "BINARY" 10485761)'
    unsupported = '("IMAGE" "PNG" ("NAME" "other.png") NIL NIL "X-MISSING" 2)'
    oversized = '("IMAGE" "PNG" ("NAME" "over.png") NIL NIL "BASE64" 99999999)'
    return (f'(({first}{second} "MIXED"){empty}{large}{unsupported}{oversized}'
            f'{empty * 5} "MIXED")', {"1.1": data, "1.2": quoted})


def display_parts(uid: int, mode: str) -> tuple[str, dict[str, bytes]]:
    if mode.startswith("body-files"):
        return file_parts(mode)
    markup = base64.b64encode((
        '<p><strong>Café</strong> notes</p>'
        '<script>void 0</script><img src="https://example.test/pixel">'
    ).encode("utf-8"))
    if mode == "body-html-invalid":
        markup = b"!!!!"
    elif mode == "body-html-limit":
        markup = base64.b64encode(b"x" * (512 * 1024 + 1))
    size = 9999999 if mode == "body-html-oversized" else len(markup)
    html = ('("TEXT" "HTML" ("CHARSET" "UTF-8") "<display>" NIL '
            f'"BASE64" {size} 1 NIL NIL NIL NIL)')
    document = b"Attached text file.\r\n"
    attachment = (f'("TEXT" "PLAIN" NIL NIL NIL "7BIT" {len(document)} 1 NIL '
                  '("ATTACHMENT" ("FILENAME" "private.txt")) NIL NIL)')
    if mode == "body-limit":
        body = b"x" * (512 * 1024 + 1)
        return f'("TEXT" "PLAIN" NIL NIL NIL "7BIT" {len(body)} 1)', {"1": body}
    if mode in ("body-calendar", "body-vcard"):
        body = b"Meeting notice"
        contact = mode == "body-vcard"
        data = base64.b64encode(b"BEGIN:VCARD\r\nVERSION:4.0\r\nFN:Alex\r\nEND:VCARD\r\n"
                                if contact else b"BEGIN:VCALENDAR\r\nEND:VCALENDAR\r\n")
        text = f'("TEXT" "PLAIN" NIL NIL NIL "7BIT" {len(body)} 1)'
        calendar = ('("TEXT" "CALENDAR" ("METHOD" "REQUEST") NIL NIL '
                    f'"BASE64" {len(data)} 1 NIL ("INLINE" NIL) NIL NIL)')
        signature = '("APPLICATION" "PKCS7-SIGNATURE" NIL NIL NIL "BASE64" 4)'
        if contact:
            calendar = calendar.replace('"CALENDAR" ("METHOD" "REQUEST")', '"VCARD" NIL')
        return (f'(({text}{calendar} "ALTERNATIVE"){signature} "SIGNED")',
                {"1.1": body, "1.2": data})
    if mode == "body-named":
        named = '("TEXT" "HTML" ("NAME" "saved.html") NIL NIL "7BIT" 10 1)'
        return f'({named}{attachment} "ALTERNATIVE" NIL NIL)', {}
    if mode == "body-bad-display":
        invalid = '("TEXT" "PLAIN" NIL NIL NIL "BASE64" 4 1)'
        return f'({invalid}{attachment} "MIXED")', {"1": b"!!!!"}
    if mode == "body-related":
        resource = '("TEXT" "PLAIN" NIL "<asset>" NIL "7BIT" 12 1)'
        return (f'({resource}{html} "RELATED" ("START" "<display>") NIL)',
                {"2": markup})
    if uid == 15:
        body = b"Caf=E9 notes\r\nA quiet =\r\nmorning."
        text = ('("TEXT" "PLAIN" ("CHARSET" "ISO-8859-1") NIL NIL '
                f'"QUOTED-PRINTABLE" {len(body)} 3 NIL ("INLINE" NIL) NIL NIL)')
        return (f'(({html}{text} "ALTERNATIVE" ("BOUNDARY" "alt") NIL)'
                f'{attachment} "MIXED" ("BOUNDARY" "mixed") NIL)',
                {"1.2": body, "1.1": markup, "2": document})
    if uid == 14:
        body = base64.b64encode("An update ✉".encode("utf-8")) + b"\r\n"
        return ('("TEXT" "PLAIN" ("CHARSET" "UTF-8") NIL NIL '
                f'"BASE64" {len(body)} 1 NIL NIL NIL NIL)', {"1": body})
    if uid == 11:
        return f'({attachment}{html} "ALTERNATIVE" NIL NIL)', {"2": markup}
    if uid == 7:
        return '("TEXT" "PLAIN" NIL NIL NIL "7BIT" 9999999 1)', {}
    return '("TEXT" "PLAIN" NIL NIL NIL "7BIT" 0 0)', {}


def handle_connection(raw: socket.socket, context: ssl.SSLContext,
                      audit: Audit, mode: str, connection_number: int,
                      sent: SentMailbox | None) -> None:
    implicit = "starttls" not in mode
    fallback = "fallback" in mode
    reject = "reject" in mode
    malformed = "malformed" in mode
    stall = "stall" in mode
    uid_validity = (900 if mode == "uidvalidity-change" and
                    connection_number > 1 else 777)
    active_mailboxes = mailboxes(uid_validity)
    stored = ()
    hits = []
    if mode.startswith("sparse"):
        sparse = tuple(replace(row, uid=uid) for row, uid in zip(
            MESSAGES, (3, 7, 1000, 800001, 800009)))
        active_mailboxes = (replace(active_mailboxes[0], messages=sparse, uid_next=900001),
                            *active_mailboxes[1:])
    if mode.startswith("move"):
        active_mailboxes = audit.folders
        if mode == "move-spam" and connection_number == 1:
            active_mailboxes = tuple(
                replace(item, name="Spam", attributes=("\\HasNoChildren",)) if item.name == "Junk" else item
                for item in active_mailboxes)
            audit.folders = active_mailboxes
        if mode == "move-localized" and connection_number == 1:
            active_mailboxes = tuple(
                replace(item, name="Archiv") if item.name == "Archive" else item
                for item in active_mailboxes)
            audit.folders = active_mailboxes
        if mode == "move-notes":
            active_mailboxes = tuple(
                replace(item, attributes=("\\XNotes", "\\HasNoChildren"))
                if item.name == "Projects/Alpha" else item
                for item in active_mailboxes)
    if mode.startswith("flags"):
        active_mailboxes = (replace(active_mailboxes[0], messages=audit.inbox),
                            *active_mailboxes[1:])
    missing_id = None
    if sent:
        if sent.auto_file and sent.auto_file.is_file():
            if not sent.save(sent.auto_file.read_bytes()):
                audit.unsupported("AUTO-FILE")
                return
        active_mailboxes = (active_mailboxes[0], sent.mailbox, *active_mailboxes[2:])
        if mode == "sent-ambiguous":
            active_mailboxes += (replace(sent.mailbox, name="OtherSent"),)
    if mode.startswith("refresh") and connection_number > 2:
        messages = (*MESSAGES[:-1], replace(MESSAGES[-1], flags=("\\Seen",)))
        active_mailboxes = (replace(active_mailboxes[0], messages=messages),
                            *active_mailboxes[1:])
    mailbox_by_name = {mailbox.name.casefold(): mailbox
                       for mailbox in active_mailboxes}
    channel = raw
    tls_active = False
    authenticated = False
    selected: Mailbox | None = None
    try:
        if implicit:
            channel = context.wrap_socket(channel, server_side=True)
            tls_active = True
            if not audit.record("TLS"):
                return
        stream = channel.makefile("rwb", buffering=0)
        send_line(stream, f"* OK [CAPABILITY {capabilities(tls_active, not implicit, fallback, mode)}] Emaild fixture")

        while (line := read_line(stream)) is not None:
            parts = line.split(" ", 2)
            if len(parts) < 2:
                audit.unsupported("MALFORMED")
                return
            tag, command = parts[0], parts[1].upper()
            argument = parts[2] if len(parts) == 3 else ""

            if (tls_active and authenticated and selected and command == "UID" and
                    argument.startswith("SEARCH UID ")):
                query = re.fullmatch(r"SEARCH UID ([0-9]+):([0-9]+)", argument)
                if not query or not audit.record("PAGE_SEARCH", ":".join(query.groups())):
                    audit.unsupported("PAGE_SEARCH")
                    return
                low, high = map(int, query.groups())
                if not 1 <= low <= high < selected.uid_next:
                    audit.unsupported("SEARCH-BOUNDS")
                    return
                hits = [row.uid for row in reversed(selected.messages) if low <= row.uid <= high]
                if mode == "sparse-foreign":
                    hits.append(low - 1)
                if mode == "sparse-duplicate":
                    hits.append(hits[0])
                if mode == "sparse-stall":
                    time.sleep(3)
                    return
                if mode != "sparse-missing":
                    send_line(stream, "* SEARCH" + "".join(f" {uid}" for uid in hits))
                result = "NO" if mode == "sparse-refused" else "OK"
                send_line(stream, f"{tag} {result} SEARCH completed")
                continue
            if (sent and tls_active and authenticated and selected and
                    selected.name == "Sent"):
                if command == "UID" and argument.startswith("SEARCH "):
                    match = re.fullmatch(r'SEARCH HEADER Message-ID "(<[^" ]+>)"', argument)
                    if not match or not audit.record("SEARCH"):
                        audit.unsupported("SEARCH")
                        return
                    if mode == "sent-search-wait" and audit.counts["SEARCH"] > 1:
                        stream.read(1)
                        return
                    found = [item.uid for item in selected.messages
                             if item.message_id == match.group(1)]
                    missing_id = None if found else match.group(1)
                    if mode == "sent-multiple":
                        found = [2, 3]
                    if mode == "sent-wrong-id":
                        found = [2]
                    if mode != "sent-missing-response":
                        send_line(stream, "* SEARCH" + "".join(f" {uid}" for uid in found))
                    send_line(stream, f"{tag} OK SEARCH completed")
                    continue
                if command == "APPEND":
                    match = re.fullmatch(r'(?:"Sent"|Sent) \((?i:\\Seen)\) \{([0-9]+)(\+?)\}', argument)
                    if (not match or not missing_id or int(match.group(1)) > 40 * 1024 * 1024
                            or not audit.record("APPEND")):
                        audit.unsupported("APPEND")
                        return
                    if audit.counts["APPEND"] == 1:
                        if mode == "sent-drop-before":
                            return
                        if mode == "sent-bye-before":
                            send_line(stream, "* BYE Closing")
                            return
                        if mode == "sent-wait-before":
                            stream.read(1)
                            return
                    if bool(match.group(2)) != (mode == "sent-literal-plus"):
                        audit.unsupported("LITERAL")
                        return
                    if not match.group(2):
                        send_line(stream, "+ send literal")
                    size = int(match.group(1))
                    data = bytearray()
                    first = audit.counts["APPEND"] == 1
                    while len(data) < size:
                        chunk = stream.read(min(size - len(data), 65536))
                        if not chunk:
                            return
                        data.extend(chunk)
                        if first and mode == "sent-drop-body":
                            return
                        if mode == "sent-stalled-body":
                            time.sleep(10)
                            return
                        if mode == "sent-slow":
                            time.sleep(len(chunk) / (3 * 1024 * 1024))
                    if read_line(stream) != "":
                        audit.unsupported("SENT-END")
                        return
                    if first and mode in ("sent-no", "sent-bad"):
                        send_line(stream, f"{tag} {mode[5:].upper()} APPEND refused")
                        continue
                    # The whole copy was received. Delay indexing until a
                    # later connection, forcing an empty recovery search.
                    if mode == "sent-late-answer":
                        time.sleep(1.8)
                    if mode in ("sent-drop-end", "sent-no-answer", "sent-bye", "sent-literal-plus"):
                        if mode == "sent-no-answer":
                            stream.read(1)
                        elif mode == "sent-bye":
                            send_line(stream, "* BYE Closing")
                        return
                    if not sent.save(bytes(data), missing_id):
                        audit.unsupported("SENT-CONTENT")
                        return
                    if mode == "sent-lost":
                        return
                    missing_id = None
                    selected = sent.mailbox
                    mailbox_by_name["sent"] = selected
                    send_line(stream, f"* {len(selected.messages)} EXISTS")
                    send_line(stream, f"{tag} OK APPEND completed")
                    continue
            if (mode.startswith("move") and tls_active and authenticated and
                    selected and command == "UID" and argument.startswith("MOVE ")):
                match = re.fullmatch(r'MOVE ([1-9]\d*(?:,[1-9]\d*){0,49}) ("[^"]+"|[^ "]+)', argument)
                target = parse_mailbox(match.group(2)) if match else None
                destination = mailbox_by_name.get((target or "").casefold())
                if (not destination or not destination.uid_validity or destination == selected or
                        not audit.record("UID_MOVE", match.group(1))):
                    audit.unsupported("MOVE")
                    return
                if mode == "move-denied":
                    send_line(stream, f"{tag} NO [NOPERM] Cannot add to folder")
                    continue
                requested = set(map(int, match.group(1).split(",")))
                found = [(index, item) for index, item in enumerate(selected.messages, 1)
                         if item.uid in requested]
                first = destination.uid_next
                copies = tuple(replace(item, uid=first + i)
                               for i, (_, item) in enumerate(found))
                destination = replace(destination, messages=destination.messages + copies,
                                      uid_next=first + len(copies))
                selected = replace(selected, messages=tuple(
                    item for item in selected.messages if item.uid not in requested))
                mailbox_by_name[selected.name.casefold()] = selected
                mailbox_by_name[destination.name.casefold()] = destination
                audit.folders = tuple(mailbox_by_name.values())
                if mode == "move-lost":
                    return
                sources = ",".join(str(item.uid) for _, item in found)
                targets = str(first) if len(copies) == 1 else f"{first}:{first + len(copies) - 1}"
                validity = destination.uid_validity
                if mode == "move-wrong-validity":
                    validity += 1
                elif mode == "move-foreign":
                    sources = "7,9"
                elif mode == "move-duplicate":
                    targets = f"{first},{first}"
                elif mode == "move-overflow":
                    targets = "1:4294967295"
                receipt = f"[COPYUID {validity} {sources} {targets}] "
                if found and mode not in ("move-absent", "move-tagged"):
                    send_line(stream, f"* OK {receipt}Moved")
                for index, _ in reversed(found):
                    send_line(stream, f"* {index} EXPUNGE")
                if mode not in ("move-tagged", "move-conflict") or not found:
                    receipt = ""
                send_line(stream, f"{tag} OK {receipt}MOVE completed")
                continue
            if (mode.startswith("cached-") and tls_active and authenticated and
                    selected and selected.name == "INBOX" and command == "UID"):
                if argument != "FETCH 3,5,14 (UID FLAGS)" or not audit.record("FLAG_REFRESH"):
                    audit.unsupported("FLAG-REFRESH")
                    return
                if mode != "cached-none":
                    fields = " ".join("kw" + str(i) for i in range(8400))
                    fields += r" abc ABC \Important $Junk \Seen \Answered \Flagged \Deleted"
                    if mode == "cached-atoms":
                        fields += " +1 a[b ]"
                    send_line(stream, f"* 1 FETCH (FLAGS ({fields}) UID 3)")
                    if mode == "cached-failed":
                        send_line(stream, f"{tag} NO Incomplete")
                        continue
                    if mode == "cached-dropped":
                        stream.write(b"* 4 FETCH (UID 14 FLAGS (")
                        stream.flush()
                        return
                    if mode == "cached-hang":
                        time.sleep(20)
                        return
                    if mode == "cached-duplicate":
                        send_line(stream, "* 1 FETCH (UID 3 FLAGS ())")
                    if mode == "cached-unexpected":
                        send_line(stream, "* 5 FETCH (UID 15 FLAGS ())")
                    if mode == "cached-changed":
                        send_line(stream, "* OK [UIDVALIDITY 900] Recreated")
                    if mode == "cached-missing":
                        send_line(stream, "* 4 FETCH (UID 14)")
                    else:
                        send_line(stream, "* 4 FETCH (UID 14 FLAGS () MODSEQ (25))")
                send_line(stream, f"{tag} OK FETCH completed")
                continue
            if (mode.startswith("flags") and tls_active and authenticated and
                    selected and selected.name == "INBOX" and command == "UID"):
                write = re.fullmatch(
                    r"STORE ([1-9]\d*(?:,[1-9]\d*){0,49}) ([-+])FLAGS\.SILENT "
                    r"\((\\Seen|\\Flagged)\)", argument)
                if write:
                    uids, sign, flag = write.groups()
                    stored = tuple(int(x) for x in uids.split(","))
                    if (len(set(stored)) != len(stored) or
                            not audit.record("FLAG_STORE", f"{uids} {sign}{flag}")):
                        audit.unsupported("STORE")
                        return
                    if mode == "flags-denied":
                        send_line(stream, f"{tag} NO [NOPERM] Cannot modify these flags")
                        continue

                    def update(message):
                        if message.uid not in stored or (
                                mode == "flags-partial" and message.uid == stored[-1]):
                            return message
                        flags = set(message.flags)
                        if sign == "+":
                            flags.add(flag)
                        else:
                            flags.discard(flag)
                        return replace(message, flags=tuple(sorted(flags)))

                    audit.inbox = tuple(map(update, selected.messages))
                    selected = replace(selected, messages=audit.inbox)
                    if mode == "flags-lost":
                        return
                    if mode == "flags-changed":
                        send_line(stream, "* OK [UIDVALIDITY 900] Recreated")
                    if mode == "flags-atoms":
                        send_line(stream, r"* 1 FETCH (FLAGS (\Seen [Junk] +1) UID 3)")
                    send_line(stream, f"{tag} OK STORE completed")
                    continue
                verify = re.fullmatch(r"FETCH ([0-9,]+) \(UID FLAGS\)", argument)
                if verify:
                    requested = tuple(int(x) for x in verify.group(1).split(","))
                    if requested != stored or not audit.record("FLAG_VERIFY"):
                        audit.unsupported("FLAG-VERIFY")
                        return
                    send_line(stream, r"* 1 FETCH (UID 3 FLAGS (\Seen) MODSEQ (4))")
                    for n, message in enumerate(selected.messages, 1):
                        if message.uid in stored:
                            fields = " ".join(message.flags)
                            if mode == "flags-unusual":
                                fields = " ".join("tag" + str(i) for i in range(8400)) + " " + fields
                            response = f"* {n} FETCH (FLAGS ({fields}) UID {message.uid})"
                            send_line(stream, response)
                            if mode == "flags-duplicate":
                                send_line(stream, response)
                    send_line(stream, f"{tag} OK FETCH completed")
                    continue
            if command in {"STORE", "COPY", "MOVE", "EXPUNGE", "APPEND",
                           "CREATE", "DELETE", "RENAME", "SUBSCRIBE",
                           "UNSUBSCRIBE", "IDLE"}:
                audit.unsupported(command)
                send_line(stream, f"{tag} BAD mutations and IDLE are disabled")
                return
            if (mode.startswith("body") and tls_active and authenticated and
                    selected and selected.name == "INBOX" and command == "UID"):
                request = re.fullmatch(
                    r"FETCH (\d+) \(UID (BODYSTRUCTURE|BODY\.PEEK\[[0-9.]+\]<0\.\d+>)\)",
                    argument)
                if request:
                    uid = int(request.group(1))
                    structure, allowed = display_parts(uid, mode)
                    if mode == "body-files-renamed" and connection_number > 2:
                        structure = structure.replace(".bin", ".dat")
                    sequence = next((i for i, item in enumerate(selected.messages, 1)
                                     if item.uid == uid), None)
                    if request.group(2) == "BODYSTRUCTURE":
                        if not audit.record("STRUCTURE"):
                            return
                        if sequence:
                            send_line(stream, f"* {sequence} FETCH (UID {uid} BODYSTRUCTURE {structure})")
                    else:
                        section = request.group(2).split("[")[1].split("]")[0]
                        body = allowed.get(section)
                        if (not sequence or body is None or
                                request.group(2) != f"BODY.PEEK[{section}]<0.{len(body)}>" or
                                not audit.record("PEEK", section)):
                            audit.unsupported("BODY-SECTION")
                            return
                        if mode == "body-stall":
                            time.sleep(30)
                            return
                        if mode in ("body-wrong-uid", "body-files-wrong-uid") or (
                                mode == "body-html-wrong-uid" and section == "1.1"):
                            uid += 1
                        if mode in ("body-wrong-part", "body-files-wrong-part"):
                            section = "2"
                        if mode in ("body-short", "body-files-short"):
                            body = body[:-1]
                        length = (100000000 if mode in ("body-oversized", "body-files-oversized")
                                  else len(body))
                        send_line(stream, f"* {sequence} FETCH (BODY[{section}]<0> {{{length}}}")
                        channel.sendall(body)
                        send_line(stream, f" UID {uid})")
                    send_line(stream, f"{tag} OK UID FETCH completed")
                    continue
            metadata = re.fullmatch(
                r"FETCH ([0-9]+:[0-9]+|[0-9]+(?:,[0-9]+)*) \(UID FLAGS RFC822\.SIZE INTERNALDATE "
                rf"BODY\.PEEK\[HEADER\.FIELDS \({HEADER_FIELDS}\)\]\)",
                argument, re.IGNORECASE)
            if ("BODY[" in line.upper() or "BODY.PEEK[" in line.upper()) and not (
                    tls_active and authenticated and selected and command == "UID" and metadata):
                audit.unsupported("BODY")
                send_line(stream, f"{tag} BAD message bodies are disabled")
                return

            if command == "CAPABILITY" and not argument:
                if not audit.record("CAPABILITY"):
                    return
                send_line(stream, f"* CAPABILITY {capabilities(tls_active, not implicit, fallback, mode)}")
                send_line(stream, f"{tag} OK CAPABILITY completed")
            elif command == "STARTTLS" and not argument:
                if implicit or tls_active or not audit.record("STARTTLS"):
                    audit.unsupported("STARTTLS")
                    send_line(stream, f"{tag} BAD STARTTLS unavailable")
                    return
                send_line(stream, f"{tag} OK Begin TLS negotiation")
                stream.close()
                channel = context.wrap_socket(channel, server_side=True)
                stream = channel.makefile("rwb", buffering=0)
                tls_active = True
                if not audit.record("TLS"):
                    return
            elif command == "AUTHENTICATE":
                auth_parts = argument.split(" ", 1)
                if (not tls_active or not auth_parts or
                        auth_parts[0].upper() != "PLAIN" or
                        not audit.record("AUTH")):
                    audit.unsupported("AUTHENTICATE")
                    send_line(stream, f"{tag} BAD AUTHENTICATE unavailable")
                    return
                if len(auth_parts) == 1:
                    send_line(stream, "+")
                    encoded = read_line(stream) or ""
                else:
                    encoded = auth_parts[1]
                accepted = (plain_credential(encoded) ==
                            (EXPECTED_LOGIN, EXPECTED_PASSWORD) and not reject)
                authenticated = accepted
                send_line(stream, f"{tag} {'OK' if accepted else 'NO'} AUTHENTICATE completed")
            elif command == "NAMESPACE" and not argument and authenticated:
                if not audit.record("NAMESPACE"):
                    return
                send_line(stream, '* NAMESPACE (("" "/")) NIL NIL')
                send_line(stream, f"{tag} OK NAMESPACE completed")
            elif command == "LIST" and authenticated:
                if not audit.record("LIST"):
                    return
                pattern = parse_mailbox(argument.split(" ", 1)[1]
                                        if " " in argument else "")
                selected_mailboxes = active_mailboxes
                if pattern and pattern.upper() == "INBOX":
                    selected_mailboxes = (active_mailboxes[0],)
                for mailbox in selected_mailboxes:
                    attributes = list(mailbox.attributes)
                    if mailbox.subscribed and not fallback:
                        attributes.append("\\Subscribed")
                    send_line(stream, f"* LIST ({' '.join(attributes)}) \"/\" {quote(mailbox.name)}")
                    if not fallback and mailbox.uid_validity:
                        listed = status_line(mailbox, True)
                        if mailbox.name == "INBOX":
                            if mode in ("inbox-lag", "body-lag", "inbox-missing"):
                                listed = listed.replace("UIDNEXT 16", "UIDNEXT 9")
                            if mode == "inbox-empty":
                                listed = listed.replace("MESSAGES 5", "MESSAGES 0")
                            if mode == "inbox-unread":
                                listed = re.sub(r"UNSEEN \d+", "UNSEEN 9", listed)
                        send_line(stream, listed)
                send_line(stream, f"{tag} OK LIST completed")
            elif command == "LSUB" and authenticated:
                if not audit.record("LSUB"):
                    return
                for mailbox in active_mailboxes:
                    if mailbox.subscribed:
                        send_line(stream, f"* LSUB () \"/\" {quote(mailbox.name)}")
                send_line(stream, f"{tag} OK LSUB completed")
            elif command == "STATUS" and authenticated:
                name = parse_mailbox(argument)
                mailbox = mailbox_by_name.get((name or "").casefold())
                if not mailbox or not mailbox.uid_validity or not audit.record("STATUS"):
                    audit.unsupported("STATUS")
                    send_line(stream, f"{tag} BAD restricted STATUS request")
                    return
                send_line(stream, status_line(mailbox, "HIGHESTMODSEQ" in argument.upper()))
                send_line(stream, f"{tag} OK STATUS completed")
            elif command in {"SELECT", "EXAMINE"} and authenticated:
                name = parse_mailbox(argument)
                mailbox = mailbox_by_name.get((name or "").casefold())
                if not mailbox or not mailbox.uid_validity or not audit.record("SELECT", mailbox.name):
                    audit.unsupported(command)
                    send_line(stream, f"{tag} BAD restricted mailbox selection")
                    return
                selected = mailbox
                send_line(stream, "* FLAGS (\\Answered \\Flagged \\Deleted \\Seen \\Draft $project)")
                send_line(stream, f"* {len(mailbox.messages)} EXISTS")
                send_line(stream, "* 0 RECENT")
                send_line(stream, f"* OK [UNSEEN {mailbox.unseen}] unseen")
                if mode.startswith("flags"):
                    flags = r"\Seen" if mode == "flags-limited" else r"\Seen \Flagged"
                    send_line(stream, f"* OK [PERMANENTFLAGS ({flags})] Allowed")
                validity = 900 if mode == "flags-stale" else mailbox.uid_validity
                send_line(stream, f"* OK [UIDVALIDITY {validity}] UIDs valid")
                if mode != "inbox-missing":
                    send_line(stream, f"* OK [UIDNEXT {mailbox.uid_next}] next UID")
                if not fallback:
                    send_line(stream, f"* OK [HIGHESTMODSEQ {mailbox.highest_mod_sequence}] modseq")
                readonly = command == "EXAMINE" or mode in ("flags-readonly", "move-readonly")
                send_line(stream, f"{tag} OK [READ-{'ONLY' if readonly else 'WRITE'}] {command} completed")
            elif command == "UID" and authenticated and selected:
                match = metadata
                if not match:
                    audit.unsupported("UID")
                    send_line(stream, f"{tag} BAD restricted UID FETCH request")
                    return
                selector = match.group(1)
                if ":" in selector:
                    low, high = map(int, selector.split(":"))
                    wanted = range(low, high + 1)
                else:
                    wanted = list(map(int, selector.split(",")))
                    if not audit.counts.get("PAGE_SEARCH") or wanted != sorted(hits)[:len(wanted)]:
                        audit.unsupported("FETCH-UIDS")
                        return
                if (not wanted or wanted[0] < 1 or len(wanted) > MAXIMUM_FETCH_WINDOW or
                        not audit.record("UID_FETCH", selector)):
                    print("VIOLATION imap UNBOUNDED-UID_FETCH", file=sys.stderr,
                          flush=True)
                    send_line(stream, f"{tag} BAD UID window exceeds fixture bound")
                    return
                if stall and mode != "sparse-stall":
                    time.sleep(30)
                    return
                if malformed:
                    send_line(stream, "* 1 FETCH (UID broken FLAGS ())")
                    send_line(stream, f"{tag} OK malformed response injected")
                    continue
                send_line(stream, r"* 1 FETCH (UID 3 FLAGS (\Seen) MODSEQ (4))")
                for sequence, message in enumerate(selected.messages, start=1):
                    if message.uid in wanted:
                        if mode == "sparse-short" and message.uid == 1000:
                            continue
                        if message.uid == 15 and mode == "header-duplicate":
                            message = replace(message, uid=14)
                        if message.uid == 15 and mode == "header-wrong-uid":
                            message = replace(message, uid=42)
                        send_fetch(stream, sequence, message, mode)
                result = "NO" if mode == "sparse-fetch-refused" and audit.counts.get("PAGE_SEARCH") else "OK"
                send_line(stream, f"{tag} {result} UID FETCH completed")
            elif command == "NOOP" and not argument and authenticated:
                if not audit.record("NOOP"):
                    return
                send_line(stream, f"{tag} OK NOOP completed")
            elif command == "LOGOUT" and not argument:
                if not audit.record("LOGOUT"):
                    return
                send_line(stream, "* BYE fixture closing")
                send_line(stream, f"{tag} OK LOGOUT completed")
                return
            else:
                audit.unsupported(command)
                send_line(stream, f"{tag} BAD unsupported command")
                return
    except (OSError, ssl.SSLError) as error:
        print(f"FIXTURE imap connection-closed {type(error).__name__}",
              file=sys.stderr, flush=True)
    finally:
        try:
            channel.close()
        except OSError:
            pass


def generate_certificate(openssl: str, directory: Path,
                         trusted_hostname: bool) -> tuple[Path, Path, str]:
    certificate = directory / "certificate.pem"
    key = directory / "key.pem"
    common_name = "localhost" if trusted_hostname else "127.0.0.1"
    subject_alt_name = "DNS:localhost" if trusted_hostname else "IP:127.0.0.1"
    subprocess.run(
        [openssl, "req", "-x509", "-newkey", "rsa:2048", "-nodes",
         "-sha256", "-days", "1", "-subj", f"/CN={common_name}",
         "-addext", f"subjectAltName={subject_alt_name}",
         "-addext", "basicConstraints=critical,CA:TRUE",
         "-keyout", str(key), "-out", str(certificate)],
        check=True, timeout=15, stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    )
    pem = certificate.read_text(encoding="ascii")
    digest = hashlib.sha256(ssl.PEM_cert_to_DER_cert(pem)).hexdigest()
    return certificate, key, digest


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument(
        "mode",
        choices=("implicit", "starttls", "fallback", "trusted-implicit",
                 "sparse", "sparse-foreign", "sparse-duplicate", "sparse-stall",
                 "sparse-missing", "sparse-short", "sparse-refused", "sparse-fetch-refused",
                 "cached-flags", "cached-none", "cached-failed", "cached-dropped",
                 "cached-changed", "cached-duplicate", "cached-unexpected",
                 "cached-missing", "cached-hang",
                 "reject", "malformed", "stall", "uidvalidity-change",
                 "header-unusual", "flags-unusual", "header-atoms", "cached-atoms",
                 "flags-atoms", "header-8bit", "header-comments", "inbox-empty", "inbox-lag",
                 "inbox-missing", "inbox-unread", "body-lag",
                 "header-oversized", "header-wrong-uid", "header-duplicate",
                 "refresh", "refresh-starttls", "rotate-before-login",
                 "body", "body-starttls", "body-wrong-uid", "body-wrong-part",
                 "body-short", "body-stall", "body-oversized", "body-limit",
                 "body-named", "body-calendar", "body-vcard", "body-bad-display", "body-related", "body-html-invalid",
                 "body-html-limit", "body-html-oversized", "body-html-wrong-uid",
                 "body-files", "body-files-starttls", "body-files-wrong-uid",
                 "body-files-wrong-part", "body-files-short", "body-files-invalid",
                 "body-files-limit", "body-files-oversized", "body-files-renamed",
                 "body-files-bad-escape", "sent-append", "sent-append-starttls",
                 "sent-ambiguous", "sent-no-role", "sent-wrong-sender",
                 "sent-slow", "sent-drop-body", "sent-no", "sent-bad",
                 "sent-no-answer", "sent-bye", "sent-drop-end",
                 "sent-drop-before", "sent-bye-before", "sent-wait-before",
                 "sent-stalled-body", "sent-literal-plus", "sent-search-wait", "sent-late-answer",
                 "sent-multiple", "sent-missing-response", "sent-lost",
                 "sent-wrong-id", "sent-empty-headers", "sent-draft",
                 "flags", "flags-starttls", "flags-limited", "flags-readonly",
                 "flags-denied", "flags-stale", "flags-changed", "flags-partial",
                 "flags-duplicate", "flags-lost",
                 "move", "move-tagged", "move-spam", "move-starttls", "move-disabled", "move-localized", "move-notes",
                 "move-no-uidplus", "move-readonly", "move-denied", "move-lost",
                 "move-absent", "move-wrong-validity", "move-foreign",
                 "move-duplicate", "move-overflow", "move-conflict"),
    )
    parser.add_argument("openssl")
    parser.add_argument("auto_file", type=Path, nargs="?")
    arguments = parser.parse_args()
    sent = None
    if arguments.mode.startswith("sent-"):
        if arguments.auto_file and not arguments.auto_file.is_absolute():
            parser.error("Expected absolute path to synthetic MIME file")
        sent = SentMailbox(arguments.mode, arguments.auto_file)
        COMMAND_LIMITS.update(CONNECT=16, TLS=16, STARTTLS=16, AUTH=8, CAPABILITY=32,
                              LIST=24, STATUS=128, SELECT=16, UID_FETCH=8, SEARCH=12,
                              APPEND=1, NAMESPACE=8, LSUB=16, NOOP=16, LOGOUT=16)
        if arguments.mode in ("sent-drop-body", "sent-no", "sent-bad", "sent-drop-before"):
            COMMAND_LIMITS["APPEND"] = 2

    if arguments.mode.startswith("move"):
        COMMAND_LIMITS.update(CONNECT=8, TLS=8, STARTTLS=8, AUTH=4, CAPABILITY=16,
                              LIST=12, STATUS=64, SELECT=12, UID_MOVE=2)
    if arguments.mode.startswith("flags"):
        COMMAND_LIMITS.update(AUTH=2, FLAG_STORE=1, FLAG_VERIFY=1)
    if arguments.mode.startswith("refresh"):
        COMMAND_LIMITS["AUTH"] = 2
    if arguments.mode in ("body-calendar", "body-vcard"):
        COMMAND_LIMITS.update(AUTH=2, STRUCTURE=2)
    if arguments.mode == "body" or arguments.mode.startswith("body-files"):
        COMMAND_LIMITS.update(CONNECT=6, TLS=6, CAPABILITY=12, AUTH=3,
                              LIST=9, STATUS=48, SELECT=6, STRUCTURE=3, PEEK=3)
    audit = Audit()
    with tempfile.TemporaryDirectory(prefix="hyprshelld-emaild-imap-") as temporary:
        certificate, key, digest = generate_certificate(
            arguments.openssl, Path(temporary),
            arguments.mode == "trusted-implicit")
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.minimum_version = ssl.TLSVersion.TLSv1_2
        context.load_cert_chain(certificate, key)

        listener = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        listener.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        listener.bind(("127.0.0.1", 0))
        listener.listen(8)
        listener.settimeout(1)
        running = True
        connection_number = 0

        def stop(_signum: int, _frame: object) -> None:
            nonlocal running
            running = False
            listener.close()

        signal.signal(signal.SIGTERM, stop)
        signal.signal(signal.SIGINT, stop)
        print(f"READY {listener.getsockname()[1]} {digest} {certificate}",
              flush=True)
        while running:
            try:
                connection, _ = listener.accept()
            except socket.timeout:
                continue
            except OSError:
                break
            connection.settimeout(35)
            if not audit.record("CONNECT"):
                connection.close()
                continue
            connection_number += 1
            if arguments.mode == "rotate-before-login" and connection_number == 2:
                certificate, key, _ = generate_certificate(
                    arguments.openssl, Path(temporary), False)
                context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
                context.minimum_version = ssl.TLSVersion.TLSv1_2
                context.load_cert_chain(certificate, key)
            threading.Thread(
                target=handle_connection,
                args=(connection, context, audit, arguments.mode, connection_number, sent),
                daemon=True,
            ).start()


if __name__ == "__main__":
    main()
