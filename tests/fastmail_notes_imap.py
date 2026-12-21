"""Read marked notes from a disposable Fastmail account without changing them."""

from dataclasses import dataclass, field
from email import policy
from email.parser import BytesHeaderParser
import imaplib
import re
import ssl


MAX_RECORDS = 16
MAX_HEADER = 16 * 1024
MAX_RECORD = 8 * 1024 * 1024
MAX_TOTAL = 32 * 1024 * 1024
SAMPLES = ("rich", "image", "edits")


class CaptureError(RuntimeError):
    """Safe to display. Never include a server reply or a credential."""


@dataclass(frozen=True)
class Record:
    uid: int
    flags: tuple[str, ...]
    raw: bytes = field(repr=False)
    modseq: int | None = None


class _Reader(imaplib.IMAP4_SSL):
    # Reject excessive literals before imaplib starts reading them.
    literal_limit = MAX_HEADER
    remaining = MAX_TOTAL + 1024 * 1024

    def read(self, size):
        if size > min(self.literal_limit, self.remaining):
            raise CaptureError("The server returned too much note data.")
        self.remaining -= size
        return super().read(size)

    def readline(self):
        line = super().readline()
        self.remaining -= len(line)
        if self.remaining < 0:
            raise CaptureError("The server response exceeded the capture limit.")
        return line

    def _log(self, line):
        # imaplib normally retains recent commands, including LOGIN.
        pass


def _ok(reply):
    if reply[0] != "OK":
        raise CaptureError("Fastmail refused a read-only request.")
    return reply[1]


def _mailbox(client):
    choices = set()
    for row in _ok(client.list('""', '"*Notes"')):
        if not isinstance(row, bytes):
            continue
        match = re.fullmatch(rb'\(([^)]*)\) (?:"([./])"|NIL) (.+)', row)
        if not match or b"\\noselect" in match[1].lower().split():
            continue
        name = match[3]
        if name.startswith(b'"') and name.endswith(b'"'):
            name = name[1:-1]
        if name.lower() == b"notes" or (match[2] and name.lower() == b"inbox" + match[2] + b"notes"):
            choices.add(name.decode("ascii"))
    if len(choices) != 1:
        raise CaptureError("Expected one Fastmail Notes mailbox. Check the test account.")
    return choices.pop()


def _uid(value):
    if not re.fullmatch(rb"[1-9][0-9]{0,9}", value) or int(value) > 0xffffffff:
        raise CaptureError("Invalid mailbox or message identifier.")
    return int(value)


def _search(client, marker):
    rows = _ok(client.uid("SEARCH", None, "UNDELETED", "SUBJECT", marker))
    if len(rows) != 1 or not isinstance(rows[0], bytes):
        raise CaptureError("Could not verify the search results.")
    values = rows[0].split(maxsplit=MAX_RECORDS)
    if len(values) > MAX_RECORDS or len(values) != len(set(values)):
        raise CaptureError("Expected at most 16 distinct messages. Choose a new marker.")
    return sorted(_uid(value) for value in values)


def _fetch(client, uid, parts, limit):
    client.literal_limit = limit
    rows = _ok(client.uid("FETCH", str(uid), f"({parts}<0.{limit}>)"))
    client.literal_limit = MAX_HEADER
    # UID and FLAGS can precede or follow the literal. Reject unsolicited
    # updates mixed into this response instead of reporting a stale snapshot.
    if (len(rows) != 2 or not isinstance(rows[0], tuple) or not isinstance(rows[1], bytes)
            or not rows[1].endswith(b")")):
        raise CaptureError("The mailbox changed during capture. Retry after sync.")
    prefix, data = rows[0]
    meta = prefix + b" " + rows[1]
    if (re.findall(rb"\bUID ([0-9]+)\b", meta) != [str(uid).encode()]
            or len(data) > limit or not prefix.endswith(b"{%d}" % len(data))):
        raise CaptureError("Could not verify the message identifier or length.")
    return meta, data


def sample_kind(headers, marker):
    subjects = headers.get_all("Subject", [])
    if len(subjects) == 1:
        for kind in SAMPLES:
            if subjects[0] == marker + " " + kind:
                return kind
    return None


def _records(client, marker):
    caps = _ok(client.capability())[0].upper().split()
    _ok(client.select(_mailbox(client), readonly=True))  # EXAMINE, never SELECT
    validity = _uid(client.response("UIDVALIDITY")[1][0])
    fields = "UID FLAGS MODSEQ" if b"CONDSTORE" in caps else "UID FLAGS"
    records = []
    remaining = MAX_TOTAL
    uids = _search(client, marker)
    for uid in uids:
        # IMAP SUBJECT is a case-insensitive substring search. Check the
        # decoded title before fetching any body, even in a test mailbox.
        meta, subject = _fetch(client, uid, "UID RFC822.SIZE BODY.PEEK[HEADER.FIELDS (SUBJECT)]", MAX_HEADER)
        if len(subject) == MAX_HEADER:
            raise CaptureError("The subject header may be truncated.")
        kind = sample_kind(BytesHeaderParser(policy=policy.default).parsebytes(subject), marker)
        if kind is None:
            continue
        size = int(re.search(rb"\bRFC822\.SIZE (\d+)\b", meta)[1])
        if not 0 < size <= min(MAX_RECORD, remaining):
            raise CaptureError("Test notes exceed 8 MiB each or 32 MiB in total.")
        meta, raw = _fetch(client, uid, fields + " BODY.PEEK[]", size)
        if len(raw) != size or sample_kind(BytesHeaderParser(policy=policy.default).parsebytes(raw), marker) != kind:
            raise CaptureError("The returned message does not match the requested note.")
        flags = re.search(rb"\bFLAGS \(([^)]*)\)", meta)[1].decode("ascii").split()
        if any(flag.casefold() == "\\deleted" for flag in flags):
            raise CaptureError("The mailbox changed during capture. Retry after sync.")
        modseq = re.search(rb"\bMODSEQ \((\d+)\)", meta)
        records.append(Record(uid, tuple(flags), raw, int(modseq[1]) if modseq else None))
        remaining -= size
    if _search(client, marker) != uids:
        raise CaptureError("The mailbox changed during capture. Retry after sync.")
    return validity, records


def capture(username: str, password: str, marker: str) -> tuple[int, list[Record]]:
    """Fetch a single run from Fastmail. Credentials and returned MIME stay in memory."""
    if not re.fullmatch(r"HSN-[0-9A-F]{8}", marker):
        raise CaptureError("Use HSN- followed by eight uppercase hexadecimal digits.")
    if not re.fullmatch(r"[!-~]{1,256}", username) or not re.fullmatch(r"[ -~]{1,256}", password):
        raise CaptureError("Check the account and app password.")
    try:
        client = _Reader("imap.fastmail.com", 993, ssl_context=ssl.create_default_context(), timeout=20)
        client.debug = 0
        try:
            _ok(client.login(username, password))
            result = _records(client, marker)
        except BaseException:
            client.shutdown()
            raise
        client.logout()
        return result
    except CaptureError:
        raise
    except Exception:
        # IMAP exception text can echo server data or authentication details.
        raise CaptureError("Fastmail capture failed. Check IMAP access and the connection.") from None
