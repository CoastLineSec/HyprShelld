"""Reopen synthetic .eml files with an independent MIME implementation."""

from email import policy
from email.parser import BytesParser
from pathlib import Path
import sys


def verify(path):
    wire = path.read_bytes()
    assert b"internal-only" not in wire
    assert all(len(line) <= 78 for line in wire.split(b"\r\n"))
    assert b"\n" not in wire.replace(b"\r\n", b"")
    assert b"\r" not in wire.replace(b"\r\n", b"")
    msg = BytesParser(policy=policy.default.clone(raise_on_defect=True)).parsebytes(wire)
    assert "Bcc" not in msg and "From" not in msg
    assert msg["X-Unsent"] == "1" and msg["Date"].datetime
    assert all(not h.defects for part in msg.walk() for h in part.values())
    body = msg.get_body(("plain",)).get_content()
    files = [(f.get_filename(), f.get_payload(decode=True)) for f in msg.iter_attachments()]
    if path.stem == "plain":
        assert msg["Subject"] == "Weekend" and "To" not in msg and "Cc" not in msg
        assert body == "First line\r\nSecond line"
        assert not files
    elif path.stem == "mixed":
        assert [a.addr_spec for a in msg["To"].addresses] == ["theo@example.test", "sam@example.test"]
        assert msg["To"].addresses[0].display_name == "Brooks, Théo"
        assert msg["Cc"].addresses[0].display_name == "李明"
        assert msg["Cc"].addresses[0].addr_spec == "lee@example.test"
        assert msg["Subject"] == "Trip 🧳 Привет " * 45
        assert body == "One\r\nTwo\r\n\r\n☕\t<text>\r\nBcc: body text"
        name = "旅の写真 🏔️" * 10 + ".jpg"
        assert files == [(name, b"a\0b\xff"), (name, b""), ('Report "final" 50%;.txt', b"x" * 1024)]
    else:
        assert path.stem == "long"
        assert len(msg["To"].addresses) == 101 and msg["To"].addresses[-1].addr_spec == "last@example.test"
        assert msg["Subject"] == "A" * 998
        assert body == "" and files == [("empty", b"")]


if __name__ == "__main__":
    verify(Path(sys.argv[1]))
